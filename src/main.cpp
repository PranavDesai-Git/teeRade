import std;
import data;
import client;

int main() {
    std::string search_name;
    std::print("search:");
    std::getline(std::cin, search_name);
    auto yahoo_search_response = parse_search_response(search_symbols(search_name));
    if (yahoo_search_response.quotes.empty()){
        std::println("not found");
        return 1;
    }
    std::size_t index;
    std::println("{}", to_string(yahoo_search_response));
    std::print("index:");
    std::cin >> index;
    if (index > yahoo_search_response.quotes.size()) {
        std::println("out of bound index");
        return 1;
    }
    auto chart = parse_chart(fetch_symbol(yahoo_search_response.quotes[index].symbol, "1m", "1d"));
    std::println("{}", to_string(chart));

    return 0;
}
