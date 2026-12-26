export module client;
import curlpp;
import std;

export void init_client() {
    static std::once_flag once;
    std::call_once(once, [] { curlpp::initialize(); });
}

std::expected<std::string, std::string> query(std::string url) {
    init_client();
    try {
        std::ostringstream response;
        curlpp::Easy request;

        request.setOpt(new curlpp::options::Url(url));
        request.setOpt(new curlpp::options::WriteStream(&response));
        request.setOpt(new curlpp::options::FollowLocation(true));

        std::list<std::string> headers = {
            "Accept: application/json",
            "User-Agent: Mozilla/5.0 (X11; Linux x86_64)"
        };
        request.setOpt(new curlpp::options::HttpHeader(headers));

        request.perform();
        return response.str();
    } catch (const curlpp::RuntimeError& e) {
        return std::unexpected(std::string{"curl runtime error: "} + e.what());
    } catch (const curlpp::LogicError& e) {
        return std::unexpected(std::string{"curl logic error: "} + e.what());
    }
}

export std::expected<std::string, std::string> search_symbols(std::string_view name){
    return query(std::format("https://query2.finance.yahoo.com/v1/finance/search?q={}&quotesCount=5&newsCount=0", curlpp::escape(std::string{name})));
}

export std::expected<std::string, std::string> fetch_symbol(std::string_view symbol, std::string_view interval, std::string_view range){
    return query(std::format(
        "https://query2.finance.yahoo.com/v8/finance/chart/{}?interval={}&range={}",
        curlpp::escape(std::string{symbol}),
        interval,
        range
    ));
}
