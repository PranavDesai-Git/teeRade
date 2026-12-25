import std;
import data;
import client;

int main() {
    std::string search_item, intervel;
    std::println("enter the company to search:");
    std::cin >> search_item;
    std::println("enter the intervel eg: 1d, 5d, 1mo, 6mo, 1y, max");
    std::cin >> intervel;
    auto yahoo_search = parse_search_response(search_symbols(search_item));
    std::println("{}",to_string(yahoo_search));
    std::println("fetching the first one from search...");
    std::println("{}",to_string(parse_chart( !yahoo_search.quotes.empty() ? fetch_symbol(yahoo_search.quotes[0].symbol, intervel) : ""))); 
}
