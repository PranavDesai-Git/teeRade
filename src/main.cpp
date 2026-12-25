import std;
import data;
import client;

int main() {
    auto a = get_data(fetch_chart());
    std::println("{}", to_string(a, std::numeric_limits<std::size_t>::max()));
}
