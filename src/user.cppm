export module user;
import std;

export struct holding {
    std::string symbol{};
    std::chrono::system_clock::time_point first_purchase{};
    std::chrono::system_clock::time_point last_purchase{};
    double average_price = 0.0;
    std::size_t quantity = 0;
};

export struct trade {
    std::string symbol{};
    double price = 0.0;
    double realized_pnl = 0.0;
    std::chrono::system_clock::time_point timestamp{};
    std::size_t quantity = 0;
    bool is_buy = false;
};

export struct portfolio {
    std::unordered_map<std::string, holding> positions{};
    std::vector<trade> trades{};
    double cash = 100000.0;

    std::expected<void, std::string> buy(
        std::string symbol,
        std::size_t quantity,
        double price,
        std::chrono::system_clock::time_point ts
    ) {
        if (quantity == 0) {
            return std::unexpected("quantity must be greater than 0");
        }
        if (price < 0.0) {
            return std::unexpected("price cannot be negative");
        }
        const double cost = price * static_cast<double>(quantity);
        if (cash < cost) {
            return std::unexpected(std::format("insufficient cash: need {:.2f}, have {:.2f}", cost, cash));
        }

        cash -= cost;
        trades.push_back({
            .symbol = symbol,
            .price = price,
            .realized_pnl = 0.0,
            .timestamp = ts,
            .quantity = quantity,
            .is_buy = true,
        });

        auto [it, inserted] = positions.try_emplace(
            symbol,
            holding{
                .symbol = symbol,
                .first_purchase = ts,
                .last_purchase = ts,
                .average_price = price,
                .quantity = quantity,
            }
        );
        if (!inserted) {
            auto& pos = it->second;
            const double total_cost = (pos.average_price * static_cast<double>(pos.quantity)) + cost;
            pos.quantity += quantity;
            pos.average_price = total_cost / static_cast<double>(pos.quantity);
            pos.last_purchase = ts;
        }
        return {};
    }

    std::expected<double, std::string> sell(
        const std::string& symbol,
        double current_price,
        std::optional<std::size_t> quantity,
        std::chrono::system_clock::time_point ts
    ) {
        auto it = positions.find(symbol);
        if (it == positions.end()) {
            return std::unexpected(std::format("no open position in {}", symbol));
        }
        auto& position = it->second;
        const std::size_t amount = quantity.value_or(position.quantity);
        if (amount == 0 || amount > position.quantity) {
            return std::unexpected(std::format("invalid sell quantity {} (held {})", amount, position.quantity));
        }

        const double realized_pnl = (current_price - position.average_price) * static_cast<double>(amount);
        cash += current_price * static_cast<double>(amount);
        trades.push_back({
            .symbol = symbol,
            .price = current_price,
            .realized_pnl = realized_pnl,
            .timestamp = ts,
            .quantity = amount,
            .is_buy = false,
        });

        if (amount == position.quantity) {
            positions.erase(it);
        } else {
            position.quantity -= amount;
        }
        return realized_pnl;
    }

    double unrealized_pnl(const std::unordered_map<std::string, double>& prices) const {
        double total = 0.0;
        for (const auto& [sym, pos] : positions) {
            if (auto it = prices.find(sym); it != prices.end()) {
                total += (it->second - pos.average_price) * static_cast<double>(pos.quantity);
            }
        }
        return total;
    }

    double total_equity(const std::unordered_map<std::string, double>& prices) const {
        double equity = cash;
        for (const auto& [sym, pos] : positions) {
            const double px = prices.contains(sym) ? prices.at(sym) : pos.average_price;
            equity += px * static_cast<double>(pos.quantity);
        }
        return equity;
    }

    double realized_pnl() const {
        double total = 0.0;
        for (const auto& t : trades) {
            total += t.realized_pnl;
        }
        return total;
    }

    void reset(double initial_cash = 100000.0) {
        positions.clear();
        trades.clear();
        cash = initial_cash;
    }
};
