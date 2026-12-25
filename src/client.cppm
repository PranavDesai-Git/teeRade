export module client;
import curlpp;
import std;

std::string query(std::string url) {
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
        std::cerr << "RuntimeError: " << e.what() << '\n';
    } catch (const curlpp::LogicError& e) {
        std::cerr << "LogicError: " << e.what() << '\n';
    }
    return "err";
}

export std::string search_symbols(std::string_view name){
    return query(std::format("https://query2.finance.yahoo.com/v1/finance/search?q={}&quotesCount=5&newsCount=0", curlpp::escape(std::string{name})));
}

export std::string fetch_symbol(std::string_view symbol){
    return query(std::format("https://query1.finance.yahoo.com/v8/finance/chart/{}?interval=1d", symbol));
}

export std::string fetch_symbol(std::string_view symbol, std::string_view range){
    return query(std::format("https://query1.finance.yahoo.com/v8/finance/chart/{}?interval=1d&range={}", symbol, range));
}
