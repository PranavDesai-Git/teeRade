export module user;
import std;

export std::chrono::system_clock::time_point current_time;

export struct holding{
    std::string symbol;
    std::chrono::system_clock::time_point first_purchase;
    std::chrono::system_clock::time_point last_purchase;
    double average_price;
    std::size_t quantity;
};

export struct trade{
    std::string symbol;
    double price;
    double realized_pnl;
    std::chrono::system_clock::time_point timestamp;
    std::size_t quantity;
    bool is_buy;
};

struct portfolio{
    std::unordered_map<std::string, holding> positions;
    std::vector<trade> trades;
    double cash;

    void buy(holding holding){
        trades.push_back({
                .symbol = holding.symbol, 
                .price = holding.average_price, 
                .realized_pnl = 0.0, 
                .timestamp = std::chrono::system_clock::now(), 
                .quantity = holding.quantity, 
                .is_buy = true
                });
        cash -= holding.average_price * holding.quantity;
        if (positions.contains(holding.symbol)){
            auto& pos = positions[holding.symbol];
            pos.average_price = ((pos.quantity * pos.average_price) + (holding.quantity * holding.average_price))/(pos.quantity + holding.quantity);
            pos.quantity += holding.quantity;
            pos.last_purchase = std::chrono::system_clock::now();
        }
        else {
            positions[holding.symbol] = holding;
        }
    }
    void sell(
        const std::string& symbol,
        double current_price,
        std::optional<std::size_t> quantity = std::nullopt
    ) {
        auto& position = positions.at(symbol);
        const std::size_t amount = quantity.value_or(position.quantity);

        trades.push_back({
                .symbol = symbol,
                .price = current_price,
                .realized_pnl = (current_price - position.average_price) * amount,
                .timestamp = std::chrono::system_clock::now(),
                .quantity = amount,
                .is_buy = false
                });
        cash += current_price * amount;
        if (amount == position.quantity){
            positions.erase(symbol);
        }
        else {
            position.quantity -= amount;
        }
    }
};

