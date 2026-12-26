import std;
import data;
import client;
import user;

namespace {

std::string_view trim(std::string_view sv) {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
    return sv;
}

template <typename T>
std::optional<T> parse_num(std::string_view sv) {
    sv = trim(sv);
    if (sv.empty()) return std::nullopt;
    T val{};
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) return std::nullopt;
    return val;
}

std::vector<std::string_view> split_ws(std::string_view sv) {
    std::vector<std::string_view> parts;
    while (true) {
        sv = trim(sv);
        if (sv.empty()) break;
        std::size_t i = 0;
        while (i < sv.size() && !std::isspace(static_cast<unsigned char>(sv[i]))) ++i;
        parts.push_back(sv.substr(0, i));
        sv.remove_prefix(i);
    }
    return parts;
}

std::chrono::system_clock::time_point default_start_time(const Data& chart) {
    const auto offset = std::chrono::seconds{chart.gmtoffset};
    const auto last_local = std::chrono::floor<std::chrono::seconds>(chart.bars.back().timestamp) + offset;
    const auto last_day = std::chrono::floor<std::chrono::days>(last_local);
    for (const auto& b : chart.bars) {
        const auto b_local = std::chrono::floor<std::chrono::seconds>(b.timestamp) + offset;
        if (std::chrono::floor<std::chrono::days>(b_local) == last_day) {
            return b.timestamp + std::chrono::minutes{15};
        }
    }
    return chart.bars.front().timestamp;
}

void print_help() {
    std::println(
        "Commands:\n"
        "  (Enter)                          Refresh current simulated time & latest bar\n"
        "  pause / unpause (or play)        Pause or resume automatic 1m/sec replay\n"
        "  speed <ms>                       Set real-time ms per simulated minute (default 1000)\n"
        "  watch                            Stream live ticks until you press Enter\n"
        "  time <HH:MM | YYYY-MM-DD HH:MM>  Jump simulated time\n"
        "  buy <qty>                        Buy qty shares at current simulated price\n"
        "  sell [qty]                       Sell qty (or all) shares at current simulated price\n"
        "  chart [count]                    Show latest count visible bars\n"
        "  portfolio                        Show cash, positions, PnL, and trades\n"
        "  quit                             Exit"
    );
}

} // namespace

int main() {
    std::string search_name;
    std::print("search: ");
    if (!std::getline(std::cin, search_name) || trim(search_name).empty()) {
        return 1;
    }

    auto yahoo_search_response = parse_search_response(search_symbols(search_name));
    if (yahoo_search_response.quotes.empty()) {
        std::println("not found");
        return 1;
    }

    std::println("{}", to_string(yahoo_search_response));
    std::print("index: ");
    std::string index_line;
    if (!std::getline(std::cin, index_line)) {
        return 1;
    }
    auto index = parse_num<std::size_t>(index_line);
    if (!index || *index >= yahoo_search_response.quotes.size()) {
        std::println("out of bound index");
        return 1;
    }

    const auto& selected_symbol = yahoo_search_response.quotes[*index].symbol;
    auto chart = parse_chart(fetch_symbol(selected_symbol, "1m", "5d"));
    if (chart.bars.empty()) {
        std::println("no historical bars returned for {}", selected_symbol);
        return 1;
    }

    std::println(
        "Loaded {} bars for {} ({} .. {} {})",
        chart.bars.size(),
        chart.symbol,
        format_local_time(chart.bars.front().timestamp, chart.gmtoffset),
        format_local_time(chart.bars.back().timestamp, chart.gmtoffset),
        chart.timezone
    );

    while (true) {
        std::print("start time [HH:MM or YYYY-MM-DD HH:MM, Enter for latest day +15m]: ");
        std::string time_line;
        if (!std::getline(std::cin, time_line)) {
            return 0;
        }
        if (trim(time_line).empty()) {
            current_time = default_start_time(chart);
            break;
        }
        if (auto parsed = parse_local_time(time_line, chart)) {
            current_time = *parsed;
            break;
        }
        std::println("invalid time format, expected HH:MM or YYYY-MM-DD HH:MM");
    }

    std::mutex state_mtx;
    std::condition_variable_any state_cv;
    portfolio pf{};
    bool paused = false;
    std::atomic<bool> watching{false};
    std::chrono::milliseconds tick_ms{1000};

    auto current_price_locked = [&]() -> std::optional<double> {
        auto vis = bars_until(chart, current_time);
        if (vis.empty()) return std::nullopt;
        return vis.back().close;
    };

    {
        std::lock_guard lock(state_mtx);
        std::println("{}", to_string(chart, 10, current_time));
    }
    print_help();

    std::jthread clock_thread([&](std::stop_token st) {
        std::unique_lock lock(state_mtx);
        while (!st.stop_requested()) {
            if (paused) {
                state_cv.wait(lock, st, [&] { return !paused; });
                if (st.stop_requested()) break;
            }

            const auto wait_for_dur = tick_ms;
            if (state_cv.wait_for(lock, st, wait_for_dur, [&] { return paused || tick_ms != wait_for_dur; })) {
                continue;
            }
            if (st.stop_requested() || paused) {
                continue;
            }

            if (current_time >= chart.bars.back().timestamp) {
                paused = true;
                if (watching.load()) {
                    std::println("[reached end of data @ {} - paused]",
                        format_local_time(current_time, chart.gmtoffset));
                }
                continue;
            }

            auto next_time = current_time + std::chrono::minutes{1};
            // Skip overnight/weekend market gaps automatically so replay doesn't stall
            auto vis_cur = bars_until(chart, current_time);
            if (vis_cur.size() < chart.bars.size()) {
                const auto next_bar_ts = chart.bars[vis_cur.size()].timestamp;
                if (next_bar_ts - next_time > std::chrono::minutes{15}) {
                    next_time = next_bar_ts;
                }
            }
            current_time = std::min(next_time, chart.bars.back().timestamp);
            const auto snap_time = current_time;
            const auto snap_px = current_price_locked();

            if (watching.load()) {
                std::println("[LIVE] {} | {} @ {}",
                    format_local_time(snap_time, chart.gmtoffset),
                    chart.symbol,
                    snap_px ? std::format("{:.2f}", *snap_px) : std::string{"no-bar"});
            }
        }
    });

    while (true) {
        std::chrono::system_clock::time_point snap_time{};
        std::optional<double> px;
        bool is_paused = false;
        {
            std::lock_guard lock(state_mtx);
            snap_time = current_time;
            px = current_price_locked();
            is_paused = paused;
        }

        std::print("[{} | {} | {} @ {}] > ",
            is_paused ? "PAUSED" : "PLAY",
            format_local_time(snap_time, chart.gmtoffset),
            chart.symbol,
            px ? std::format("{:.2f}", *px) : std::string{"no-bar"});

        std::string line;
        if (!std::getline(std::cin, line)) {
            break;
        }

        auto args = split_ws(line);
        if (args.empty()) {
            std::lock_guard lock(state_mtx);
            std::println("{}", to_string(chart, 5, current_time));
            continue;
        }

        const auto cmd = args[0];
        if (cmd == "quit" || cmd == "q" || cmd == "exit") {
            break;
        } else if (cmd == "help" || cmd == "h") {
            print_help();
        } else if (cmd == "pause") {
            {
                std::lock_guard lock(state_mtx);
                paused = true;
                std::println("paused @ {}", format_local_time(current_time, chart.gmtoffset));
            }
            state_cv.notify_all();
        } else if (cmd == "unpause" || cmd == "play" || cmd == "resume") {
            {
                std::lock_guard lock(state_mtx);
                paused = false;
                std::println("resumed @ {} (1m every {}ms)",
                    format_local_time(current_time, chart.gmtoffset), tick_ms.count());
            }
            state_cv.notify_all();
        } else if (cmd == "speed") {
            if (args.size() < 2) {
                std::lock_guard lock(state_mtx);
                std::println("current speed: 1m every {}ms", tick_ms.count());
                continue;
            }
            auto ms = parse_num<std::int64_t>(args[1]);
            if (!ms || *ms < 20) {
                std::println("invalid speed (minimum 20ms)");
                continue;
            }
            {
                std::lock_guard lock(state_mtx);
                tick_ms = std::chrono::milliseconds{*ms};
                std::println("speed set to 1m every {}ms", *ms);
            }
            state_cv.notify_all();
        } else if (cmd == "watch" || cmd == "w") {
            std::println("watching live ticks (press Enter to return to prompt)...");
            watching.store(true);
            std::string dummy;
            std::getline(std::cin, dummy);
            watching.store(false);
        } else if (cmd == "time" || cmd == "t") {
            const auto pos = line.find(cmd);
            auto rest = trim(std::string_view{line}.substr(pos + cmd.size()));
            std::lock_guard lock(state_mtx);
            if (auto parsed = parse_local_time(rest, chart)) {
                current_time = *parsed;
                std::println("{}", to_string(chart, 10, current_time));
            } else {
                std::println("invalid time, expected HH:MM or YYYY-MM-DD HH:MM");
            }
        } else if (cmd == "chart" || cmd == "c") {
            std::size_t count = 10;
            if (args.size() >= 2) {
                auto parsed = parse_num<std::size_t>(args[1]);
                if (!parsed || *parsed == 0) {
                    std::println("invalid count");
                    continue;
                }
                count = *parsed;
            }
            std::lock_guard lock(state_mtx);
            std::println("{}", to_string(chart, count, current_time));
        } else if (cmd == "buy" || cmd == "b") {
            if (args.size() < 2) {
                std::println("usage: buy <qty>");
                continue;
            }
            auto qty = parse_num<std::size_t>(args[1]);
            if (!qty) {
                std::println("invalid quantity");
                continue;
            }
            std::lock_guard lock(state_mtx);
            auto cur_px = current_price_locked();
            if (!cur_px) {
                std::println("no bar available at current simulated time");
                continue;
            }
            if (auto res = pf.buy(chart.symbol, *qty, *cur_px, current_time); !res) {
                std::println("buy failed: {}", res.error());
            } else {
                std::println("BOUGHT {} {} @ {:.2f} at {} (cash: {:.2f})",
                    *qty, chart.symbol, *cur_px,
                    format_local_time(current_time, chart.gmtoffset), pf.cash);
            }
        } else if (cmd == "sell") {
            std::optional<std::size_t> qty;
            if (args.size() >= 2) {
                qty = parse_num<std::size_t>(args[1]);
                if (!qty) {
                    std::println("invalid quantity");
                    continue;
                }
            }
            std::lock_guard lock(state_mtx);
            auto cur_px = current_price_locked();
            if (!cur_px) {
                std::println("no bar available at current simulated time");
                continue;
            }
            if (auto res = pf.sell(chart.symbol, *cur_px, qty, current_time); !res) {
                std::println("sell failed: {}", res.error());
            } else {
                std::println("SOLD {} @ {:.2f} at {} (realized PnL: {:+.2f}, cash: {:.2f})",
                    chart.symbol, *cur_px,
                    format_local_time(current_time, chart.gmtoffset), *res, pf.cash);
            }
        } else if (cmd == "portfolio" || cmd == "p") {
            std::lock_guard lock(state_mtx);
            std::unordered_map<std::string, double> prices;
            if (auto cur_px = current_price_locked()) prices[chart.symbol] = *cur_px;
            std::print("{}", to_string(pf, prices, chart.gmtoffset));
        } else {
            std::println("unknown command '{}'; type 'help'", cmd);
        }
    }

    clock_thread.request_stop();
    state_cv.notify_all();
    return 0;
}
