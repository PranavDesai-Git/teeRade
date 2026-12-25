import std;
import data;
import curlpp;

std::string getJson() {
    try {
        std::ostringstream response;
        curlpp::Easy request;

        request.setOpt(new curlpp::options::Url(
            "https://query2.finance.yahoo.com/v8/finance/chart/RELIANCE.NS?interval=1d&range=1d"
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

int main() {
    auto a = get_data(getJson());
    std::println("{}", to_string(a, std::numeric_limits<std::size_t>::max()));
}
