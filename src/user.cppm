export module user;
import std;
import data;

export std::chrono::system_clock::time_point current_time{};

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
        std::chrono::system_clock::time_point ts = current_time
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
        std::optional<std::size_t> quantity = std::nullopt,
        std::chrono::system_clock::time_point ts = current_time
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
};

export std::string to_string(
    const portfolio& p,
    const std::unordered_map<std::string, double>& prices,
    std::int64_t gmtoffset = 0
) {
    std::string out;
    out += std::format("Cash: {:.2f} | Unrealized PnL: {:+.2f} | Equity: {:.2f}\n",
        p.cash, p.unrealized_pnl(prices), p.total_equity(prices));

    if (p.positions.empty()) {
        out += "Positions: (none)\n";
    } else {
        out += "Positions:\n";
        for (const auto& [sym, pos] : p.positions) {
            const double px = prices.contains(sym) ? prices.at(sym) : pos.average_price;
            const double pnl = (px - pos.average_price) * static_cast<double>(pos.quantity);
            out += std::format("  {:<14} qty={:<6} avg={:.2f} cur={:.2f} pnl={:+.2f}\n",
                sym, pos.quantity, pos.average_price, px, pnl);
        }
    }

    if (!p.trades.empty()) {
        out += "Recent trades:\n";
        const std::size_t start = p.trades.size() > 5 ? p.trades.size() - 5 : 0;
        for (std::size_t i = start; i < p.trades.size(); ++i) {
            const auto& t = p.trades[i];
            out += std::format("  {} {:<4} {:<12} qty={} @ {:.2f} (realized {:+.2f})\n",
                format_local_time(t.timestamp, gmtoffset),
                t.is_buy ? "BUY" : "SELL",
                t.symbol, t.quantity, t.price, t.realized_pnl);
        }
    }
    return out;
}
