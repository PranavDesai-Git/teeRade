export module client;
import curlpp;
import std;

export std::string fetch_chart() {
    try {
        std::ostringstream response;
        curlpp::Easy request;

        request.setOpt(new curlpp::options::Url(
            "https://query2.finance.yahoo.com/v8/finance/chart/RELIANCE.NS?interval=1d&range=1mo"
        ));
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
