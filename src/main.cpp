import std;
import server;

int main(int argc, char** argv) {
    std::string host = "0.0.0.0";
    std::uint16_t port = 8080;

    if (const char* env_port = std::getenv("PORT")) {
        std::uint16_t parsed{};
        std::string_view sv{env_port};
        auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), parsed);
        if (ec == std::errc{} && ptr == sv.data() + sv.size() && parsed > 0) {
            port = parsed;
        }
    }

    for (int i = 1; i < argc; ++i) {
        std::string_view arg{argv[i]};
        if ((arg == "--host" || arg == "-H") && i + 1 < argc) {
            host = argv[++i];
        } else if ((arg == "--port" || arg == "-p") && i + 1 < argc) {
            std::string_view val{argv[++i]};
            std::uint16_t parsed{};
            auto [ptr, ec] = std::from_chars(val.data(), val.data() + val.size(), parsed);
            if (ec != std::errc{} || ptr != val.data() + val.size()) {
                std::println("invalid port: {}", val);
                return 1;
            }
            port = parsed;
        } else {
            std::println("usage: {} [--host <addr>] [--port <port>]", argv[0]);
            return 1;
        }
    }

    TradingServer srv;
    srv.start(host, port);
    srv.wait();
    return 0;
}
