module;
#include "glaze/net/http_server.hpp"
export module server;

import std;
import client;
import data;
import user;

namespace {

std::int64_t to_epoch_seconds(std::chrono::system_clock::time_point tp) {
    return std::chrono::duration_cast<std::chrono::seconds>(tp.time_since_epoch()).count();
}

std::chrono::system_clock::time_point from_epoch_seconds(std::int64_t sec) {
    return std::chrono::sys_seconds{std::chrono::seconds{sec}};
}

template <typename T>
std::optional<T> parse_num(std::string_view sv) {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
    if (sv.empty()) return std::nullopt;
    T val{};
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) return std::nullopt;
    return val;
}

template <typename T>
bool parse_json_body(const glz::request& req, glz::response& res, T& out) {
    if (req.body.empty()) {
        return true;
    }
    auto ec = glz::read<glz::opts{.error_on_unknown_keys = false}>(out, req.body);
    if (ec) {
        res.status(400).json(glz::generic{{"error", std::string{"invalid JSON body: "} + glz::format_error(ec, req.body)}});
        return false;
    }
    return true;
}

void send_error(glz::response& res, int code, std::string_view msg) {
    res.status(code).json(glz::generic{{"error", std::string{msg}}});
}

void serve_file(glz::response& res, std::string_view path, std::string_view content_type) {
    std::ifstream file(std::string{path}, std::ios::binary);
    if (!file) {
        res.status(404).content_type("text/plain").body("not found");
        return;
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    res.status(200)
       .content_type(content_type)
       .header("Cache-Control", "no-cache")
       .body(ss.str());
}

} // namespace

export struct ErrorResponse {
    std::string error{};
};

export struct HealthResponse {
    std::string status{"ok"};
    bool loaded{false};
    std::string symbol{};
};

export struct SearchQuoteDto {
    std::string symbol{};
    std::string shortname{};
    std::string longname{};
    std::string exchange{};
    std::string exch_disp{};
    std::string quote_type{};
    std::string type_disp{};
    double score{0.0};
    std::string sector{};
    std::string sector_disp{};
    std::string industry{};
    std::string industry_disp{};
};

export struct SearchResponseDto {
    int count{0};
    int total_time_ms{0};
    std::vector<SearchQuoteDto> quotes{};
};

export struct BarDto {
    std::int64_t timestamp{0};
    std::string local_time{};
    double open{0.0};
    double high{0.0};
    double low{0.0};
    double close{0.0};
    double adjclose{0.0};
    std::int64_t volume{0};
};

export struct ChartMetaDto {
    std::string symbol{};
    std::string currency{};
    std::string full_exchange_name{};
    std::string instrument_type{};
    std::string timezone{};
    std::string utc_offset{};
    std::int64_t gmtoffset{0};
    double regular_market_price{0.0};
    double regular_market_change_percent{0.0};
    double fullday_price{0.0};
    double fullday_change{0.0};
    double fullday_change_percent{0.0};
    double chart_previous_close{0.0};
    double fifty_two_week_high{0.0};
    double fifty_two_week_low{0.0};
    double regular_market_day_high{0.0};
    double regular_market_day_low{0.0};
    std::int64_t regular_market_volume{0};
};

export struct ChartResponseDto {
    ChartMetaDto meta{};
    std::size_t visible_bars{0};
    std::size_t total_bars{0};
    std::vector<BarDto> bars{};
};

export struct SimStateDto {
    bool loaded{false};
    bool paused{true};
    bool at_end{false};
    std::int64_t tick_ms{1000};
    std::string symbol{};
    std::string currency{};
    std::string timezone{};
    std::string utc_offset{};
    std::int64_t gmtoffset{0};
    std::int64_t current_time{0};
    std::string current_time_local{};
    std::optional<double> current_price{};
    std::optional<BarDto> latest_bar{};
    std::size_t visible_bars{0};
    std::size_t total_bars{0};
    std::int64_t range_start{0};
    std::string range_start_local{};
    std::int64_t range_end{0};
    std::string range_end_local{};
};

export struct LoadSimRequest {
    std::string symbol{};
    std::optional<std::string> interval{};
    std::optional<std::string> range{};
    std::optional<std::string> start_time{};
    std::optional<std::int64_t> start_timestamp{};
    std::optional<bool> paused{};
};

export struct SpeedRequest {
    std::int64_t tick_ms{1000};
};

export struct TimeJumpRequest {
    std::optional<std::string> time{};
    std::optional<std::int64_t> timestamp{};
};

export struct StepRequest {
    std::optional<std::int64_t> minutes{};
};

export struct BuyRequest {
    std::optional<std::string> symbol{};
    std::size_t quantity{0};
};

export struct SellRequest {
    std::optional<std::string> symbol{};
    std::optional<std::size_t> quantity{};
};

export struct ResetPortfolioRequest {
    std::optional<double> cash{};
};

export struct PositionDto {
    std::string symbol{};
    std::size_t quantity{0};
    double average_price{0.0};
    double current_price{0.0};
    double market_value{0.0};
    double unrealized_pnl{0.0};
    std::int64_t first_purchase{0};
    std::string first_purchase_local{};
    std::int64_t last_purchase{0};
    std::string last_purchase_local{};
};

export struct TradeDto {
    std::string symbol{};
    std::string side{};
    std::size_t quantity{0};
    double price{0.0};
    double realized_pnl{0.0};
    std::int64_t timestamp{0};
    std::string local_time{};
};

export struct PortfolioDto {
    double cash{0.0};
    double realized_pnl{0.0};
    double unrealized_pnl{0.0};
    double total_equity{0.0};
    std::vector<PositionDto> positions{};
    std::vector<TradeDto> trades{};
};

export struct TradeResponseDto {
    TradeDto trade{};
    PortfolioDto portfolio{};
};

namespace {

BarDto make_bar_dto(const Bar& b, std::int64_t gmtoffset) {
    return BarDto{
        .timestamp = to_epoch_seconds(b.timestamp),
        .local_time = format_local_time(b.timestamp, gmtoffset),
        .open = b.open,
        .high = b.high,
        .low = b.low,
        .close = b.close,
        .adjclose = b.adjclose,
        .volume = b.volume,
    };
}

ChartMetaDto make_chart_meta_dto(const Data& d) {
    return ChartMetaDto{
        .symbol = d.symbol,
        .currency = d.currency,
        .full_exchange_name = d.fullExchangeName,
        .instrument_type = d.instrumentType,
        .timezone = d.timezone,
        .utc_offset = format_utc_offset(d.gmtoffset),
        .gmtoffset = d.gmtoffset,
        .regular_market_price = d.regularMarketPrice,
        .regular_market_change_percent = d.regularMarketChangePercent,
        .fullday_price = d.fulldayPrice,
        .fullday_change = d.fulldayChange,
        .fullday_change_percent = d.fulldayChangePercent,
        .chart_previous_close = d.chartPreviousClose,
        .fifty_two_week_high = d.fiftyTwoWeekHigh,
        .fifty_two_week_low = d.fiftyTwoWeekLow,
        .regular_market_day_high = d.regularMarketDayHigh,
        .regular_market_day_low = d.regularMarketDayLow,
        .regular_market_volume = d.regularMarketVolume,
    };
}

ChartResponseDto make_chart_response_dto(
    const Data& d,
    std::span<const Bar> visible,
    std::optional<std::size_t> limit = std::nullopt
) {
    ChartResponseDto out{};
    out.meta = make_chart_meta_dto(d);
    out.visible_bars = visible.size();
    out.total_bars = d.bars.size();

    const std::size_t count = limit ? std::min(visible.size(), *limit) : visible.size();
    const std::size_t start = visible.size() - count;
    out.bars.reserve(count);
    for (std::size_t i = start; i < visible.size(); ++i) {
        out.bars.push_back(make_bar_dto(visible[i], d.gmtoffset));
    }
    return out;
}

TradeDto make_trade_dto(const trade& t, std::int64_t gmtoffset) {
    return TradeDto{
        .symbol = t.symbol,
        .side = t.is_buy ? "BUY" : "SELL",
        .quantity = t.quantity,
        .price = t.price,
        .realized_pnl = t.realized_pnl,
        .timestamp = to_epoch_seconds(t.timestamp),
        .local_time = format_local_time(t.timestamp, gmtoffset),
    };
}

std::optional<std::chrono::system_clock::time_point> parse_time_spec(
    const std::optional<std::string>& text,
    const std::optional<std::int64_t>& timestamp,
    const Data& ref
) {
    if (timestamp) {
        return from_epoch_seconds(*timestamp);
    }
    if (!text) {
        return std::nullopt;
    }
    std::string normalized = *text;
    for (char& c : normalized) {
        if (c == 'T') c = ' ';
    }
    if (auto parsed = parse_local_time(normalized, ref)) {
        return parsed;
    }
    if (auto epoch = parse_num<std::int64_t>(normalized)) {
        return from_epoch_seconds(*epoch);
    }
    return std::nullopt;
}

} // namespace

export class TradingServer {
public:
    TradingServer() = default;
    ~TradingServer() { stop(); }

    TradingServer(const TradingServer&) = delete;
    TradingServer& operator=(const TradingServer&) = delete;

    void start(std::string_view host = "0.0.0.0", std::uint16_t port = 8080, std::optional<std::size_t> threads = std::nullopt) {
        init_client();
        register_routes();
        start_clock_thread();
        http_.bind(host, port);
        http_.with_signals();
        http_.start(threads);
        std::println("teeRade server listening on http://{}:{}", host, http_.port());
    }

    void wait() {
        http_.wait_for_signal();
        stop();
    }

    void stop() {
        if (clock_thread_.joinable()) {
            clock_thread_.request_stop();
            state_cv_.notify_all();
            clock_thread_.join();
        }
        close_all_subscribers();
        http_.stop();
    }

    std::uint16_t port() const {
        return http_.port();
    }

private:
    glz::http_server<> http_{};
    bool routes_registered_{false};

    mutable std::mutex state_mtx_;
    std::condition_variable_any state_cv_;

    Data chart_{};
    std::unordered_map<std::string, Data> chart_cache_{};
    std::chrono::system_clock::time_point current_time_{};
    bool paused_{true};
    std::chrono::milliseconds tick_ms_{1000};
    portfolio pf_{};
    std::unordered_map<std::string, double> last_prices_{};

    std::mutex subs_mtx_;
    std::vector<std::shared_ptr<glz::streaming_connection_interface>> subscribers_;

    std::jthread clock_thread_;

    std::optional<double> current_price_locked() const {
        if (chart_.bars.empty()) return std::nullopt;
        auto vis = bars_until(chart_, current_time_);
        if (vis.empty()) return std::nullopt;
        return vis.back().close;
    }

    static std::string make_cache_key(std::string_view symbol, std::string_view interval, std::string_view range) {
        std::string key;
        key.reserve(symbol.size() + interval.size() + range.size() + 2);
        for (char c : symbol) {
            key.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
        key.push_back('|');
        key.append(interval);
        key.push_back('|');
        key.append(range);
        return key;
    }

    std::expected<Data, std::pair<int, std::string>> fetch_or_get_chart(
        std::string_view symbol,
        std::string_view interval,
        std::string_view range
    ) {
        const std::string key = make_cache_key(symbol, interval, range);
        {
            std::lock_guard lock(state_mtx_);
            if (auto it = chart_cache_.find(key); it != chart_cache_.end()) {
                return it->second;
            }
        }

        auto raw = fetch_symbol(symbol, interval, range);
        if (!raw) {
            return std::unexpected(std::pair{502, raw.error()});
        }
        auto parsed = parse_chart(*raw);
        if (!parsed) {
            return std::unexpected(std::pair{502, std::string{"failed to parse chart response: "} + parsed.error()});
        }
        if (parsed->bars.empty()) {
            return std::unexpected(std::pair{404, std::string{"no historical bars returned for symbol"}});
        }

        {
            std::lock_guard lock(state_mtx_);
            chart_cache_[key] = *parsed;
        }
        return *parsed;
    }

    void sync_active_price_locked() {
        if (!chart_.symbol.empty()) {
            if (auto px = current_price_locked()) {
                last_prices_[chart_.symbol] = *px;
            }
        }
        for (const auto& [_, cached] : chart_cache_) {
            if (cached.symbol.empty() || cached.symbol == chart_.symbol || cached.bars.empty()) continue;
            auto vis = bars_until(cached, current_time_);
            if (!vis.empty()) {
                last_prices_[cached.symbol] = vis.back().close;
            }
        }
    }

    // Advance simulation clock by 1 minute, skipping market gaps > 15 minutes
    bool advance_one_minute_locked() {
        if (chart_.bars.empty()) return false;
        if (current_time_ >= chart_.bars.back().timestamp) {
            paused_ = true;
            return false;
        }

        auto next_time = current_time_ + std::chrono::minutes{1};
        auto vis_cur = bars_until(chart_, current_time_);
        if (vis_cur.size() < chart_.bars.size()) {
            const auto next_bar_ts = chart_.bars[vis_cur.size()].timestamp;
            if (next_bar_ts - next_time > std::chrono::minutes{15}) {
                next_time = next_bar_ts;
            }
        }
        current_time_ = std::min(next_time, chart_.bars.back().timestamp);
        if (current_time_ >= chart_.bars.back().timestamp) {
            paused_ = true;
        }
        sync_active_price_locked();
        return true;
    }

    SimStateDto build_sim_state_locked() const {
        SimStateDto dto{};
        dto.paused = paused_;
        dto.tick_ms = tick_ms_.count();
        if (chart_.bars.empty()) {
            return dto;
        }

        dto.loaded = true;
        dto.at_end = current_time_ >= chart_.bars.back().timestamp;
        dto.symbol = chart_.symbol;
        dto.currency = chart_.currency;
        dto.timezone = chart_.timezone;
        dto.utc_offset = format_utc_offset(chart_.gmtoffset);
        dto.gmtoffset = chart_.gmtoffset;
        dto.current_time = to_epoch_seconds(current_time_);
        dto.current_time_local = format_local_time(current_time_, chart_.gmtoffset);
        dto.total_bars = chart_.bars.size();
        dto.range_start = to_epoch_seconds(chart_.bars.front().timestamp);
        dto.range_start_local = format_local_time(chart_.bars.front().timestamp, chart_.gmtoffset);
        dto.range_end = to_epoch_seconds(chart_.bars.back().timestamp);
        dto.range_end_local = format_local_time(chart_.bars.back().timestamp, chart_.gmtoffset);

        auto vis = bars_until(chart_, current_time_);
        dto.visible_bars = vis.size();
        if (!vis.empty()) {
            dto.current_price = vis.back().close;
            dto.latest_bar = make_bar_dto(vis.back(), chart_.gmtoffset);
        }
        return dto;
    }

    PortfolioDto build_portfolio_dto_locked() const {
        PortfolioDto dto{};
        dto.cash = pf_.cash;
        dto.realized_pnl = pf_.realized_pnl();
        dto.unrealized_pnl = pf_.unrealized_pnl(last_prices_);
        dto.total_equity = pf_.total_equity(last_prices_);

        const std::int64_t offset = chart_.gmtoffset;
        dto.positions.reserve(pf_.positions.size());
        for (const auto& [sym, pos] : pf_.positions) {
            const double px = last_prices_.contains(sym) ? last_prices_.at(sym) : pos.average_price;
            const double market_val = px * static_cast<double>(pos.quantity);
            const double upnl = (px - pos.average_price) * static_cast<double>(pos.quantity);
            dto.positions.push_back(PositionDto{
                .symbol = pos.symbol,
                .quantity = pos.quantity,
                .average_price = pos.average_price,
                .current_price = px,
                .market_value = market_val,
                .unrealized_pnl = upnl,
                .first_purchase = to_epoch_seconds(pos.first_purchase),
                .first_purchase_local = format_local_time(pos.first_purchase, offset),
                .last_purchase = to_epoch_seconds(pos.last_purchase),
                .last_purchase_local = format_local_time(pos.last_purchase, offset),
            });
        }
        std::ranges::sort(dto.positions, {}, &PositionDto::symbol);

        dto.trades.reserve(pf_.trades.size());
        for (const auto& t : pf_.trades) {
            dto.trades.push_back(make_trade_dto(t, offset));
        }
        return dto;
    }

    template <typename T>
    void broadcast_event(std::string_view event_type, const T& payload) {
        std::string json_str;
        if (auto ec = glz::write_json(payload, json_str); ec) {
            return;
        }
        std::lock_guard lock(subs_mtx_);
        std::erase_if(subscribers_, [](const auto& sub) { return !sub || !sub->is_open(); });
        for (const auto& sub : subscribers_) {
            sub->send_event(event_type, json_str);
        }
    }

    void close_all_subscribers() {
        std::vector<std::shared_ptr<glz::streaming_connection_interface>> copy;
        {
            std::lock_guard lock(subs_mtx_);
            copy.swap(subscribers_);
        }
        for (const auto& sub : copy) {
            if (sub && sub->is_open()) {
                sub->close();
            }
        }
    }

    void start_clock_thread() {
        clock_thread_ = std::jthread([this](std::stop_token st) {
            std::unique_lock lock(state_mtx_);
            while (!st.stop_requested()) {
                if (paused_ || chart_.bars.empty()) {
                    state_cv_.wait(lock, st, [this] { return !paused_ && !chart_.bars.empty(); });
                    if (st.stop_requested()) break;
                }

                const auto wait_dur = tick_ms_;
                if (state_cv_.wait_for(lock, st, wait_dur, [this, wait_dur] {
                        return paused_ || chart_.bars.empty() || tick_ms_ != wait_dur;
                    })) {
                    continue;
                }
                if (st.stop_requested() || paused_ || chart_.bars.empty()) {
                    continue;
                }

                const bool advanced = advance_one_minute_locked();
                auto snap = build_sim_state_locked();
                lock.unlock();

                broadcast_event(advanced ? "tick" : "state", snap);

                lock.lock();
            }
        });
    }

    void register_routes() {
        if (routes_registered_) return;
        routes_registered_ = true;

        http_.enable_cors();

        http_.get("/", [](const glz::request&, glz::response& res) {
            serve_file(res, "web/index.html", "text/html; charset=utf-8");
        });
        http_.get("/index.html", [](const glz::request&, glz::response& res) {
            serve_file(res, "web/index.html", "text/html; charset=utf-8");
        });
        http_.get("/style.css", [](const glz::request&, glz::response& res) {
            serve_file(res, "web/style.css", "text/css; charset=utf-8");
        });
        http_.get("/chart.js", [](const glz::request&, glz::response& res) {
            serve_file(res, "web/chart.js", "application/javascript; charset=utf-8");
        });
        http_.get("/app.js", [](const glz::request&, glz::response& res) {
            serve_file(res, "web/app.js", "application/javascript; charset=utf-8");
        });

        http_.get("/api/health", [this](const glz::request&, glz::response& res) {
            std::lock_guard lock(state_mtx_);
            res.json(HealthResponse{
                .status = "ok",
                .loaded = !chart_.bars.empty(),
                .symbol = chart_.symbol,
            });
        });

        http_.get("/api/search", [](const glz::request& req, glz::response& res) {
            auto it = req.query.find("q");
            if (it == req.query.end() || it->second.empty()) {
                send_error(res, 400, "missing required query parameter 'q'");
                return;
            }
            auto raw = search_symbols(it->second);
            if (!raw) {
                send_error(res, 502, raw.error());
                return;
            }
            auto parsed = parse_search_response(*raw);
            if (!parsed) {
                send_error(res, 502, std::string{"failed to parse search response: "} + parsed.error());
                return;
            }

            SearchResponseDto out{
                .count = parsed->count,
                .total_time_ms = parsed->totalTime,
            };
            out.quotes.reserve(parsed->quotes.size());
            for (const auto& q : parsed->quotes) {
                out.quotes.push_back(SearchQuoteDto{
                    .symbol = q.symbol,
                    .shortname = q.shortname,
                    .longname = q.longname,
                    .exchange = q.exchange,
                    .exch_disp = q.exchDisp,
                    .quote_type = q.quoteType,
                    .type_disp = q.typeDisp,
                    .score = q.score,
                    .sector = q.sector,
                    .sector_disp = q.sectorDisp,
                    .industry = q.industry,
                    .industry_disp = q.industryDisp,
                });
            }
            res.json(out);
        });

        http_.get("/api/quote", [this](const glz::request& req, glz::response& res) {
            auto sym_it = req.query.find("symbol");
            if (sym_it == req.query.end() || sym_it->second.empty()) {
                send_error(res, 400, "missing required query parameter 'symbol'");
                return;
            }
            const std::string interval = req.query.contains("interval") ? req.query.at("interval") : "1m";
            const std::string range = req.query.contains("range") ? req.query.at("range") : "5d";

            auto parsed = fetch_or_get_chart(sym_it->second, interval, range);
            if (!parsed) {
                send_error(res, parsed.error().first, parsed.error().second);
                return;
            }

            std::span<const Bar> all_bars{parsed->bars.data(), parsed->bars.size()};
            res.json(make_chart_response_dto(*parsed, all_bars));
        });

        http_.post("/api/sim/load", [this](const glz::request& req, glz::response& res) {
            LoadSimRequest body{};
            if (!parse_json_body(req, res, body)) return;
            if (body.symbol.empty()) {
                send_error(res, 400, "missing required field 'symbol'");
                return;
            }

            const std::string interval = body.interval.value_or("1m");
            const std::string range = body.range.value_or("5d");
            auto parsed = fetch_or_get_chart(body.symbol, interval, range);
            if (!parsed) {
                send_error(res, parsed.error().first, parsed.error().second);
                return;
            }

            std::chrono::system_clock::time_point start_tp{};
            if (body.start_time || body.start_timestamp) {
                auto tp = parse_time_spec(body.start_time, body.start_timestamp, *parsed);
                if (!tp) {
                    send_error(res, 400, "invalid start_time; expected HH:MM, YYYY-MM-DD HH:MM, or unix timestamp");
                    return;
                }
                start_tp = *tp;
            } else {
                start_tp = default_start_time(*parsed);
            }

            SimStateDto snap{};
            {
                std::lock_guard lock(state_mtx_);
                chart_ = std::move(*parsed);
                current_time_ = start_tp;
                paused_ = body.paused.value_or(false);
                sync_active_price_locked();
                snap = build_sim_state_locked();
            }
            state_cv_.notify_all();
            broadcast_event("state", snap);
            res.json(snap);
        });

        http_.get("/api/sim/state", [this](const glz::request&, glz::response& res) {
            std::lock_guard lock(state_mtx_);
            res.json(build_sim_state_locked());
        });

        http_.post("/api/sim/play", [this](const glz::request&, glz::response& res) {
            SimStateDto snap{};
            {
                std::lock_guard lock(state_mtx_);
                if (chart_.bars.empty()) {
                    send_error(res, 409, "no simulation chart loaded");
                    return;
                }
                paused_ = false;
                snap = build_sim_state_locked();
            }
            state_cv_.notify_all();
            broadcast_event("state", snap);
            res.json(snap);
        });

        http_.post("/api/sim/pause", [this](const glz::request&, glz::response& res) {
            SimStateDto snap{};
            {
                std::lock_guard lock(state_mtx_);
                paused_ = true;
                snap = build_sim_state_locked();
            }
            state_cv_.notify_all();
            broadcast_event("state", snap);
            res.json(snap);
        });

        http_.post("/api/sim/speed", [this](const glz::request& req, glz::response& res) {
            SpeedRequest body{};
            if (!parse_json_body(req, res, body)) return;
            if (body.tick_ms < 20) {
                send_error(res, 400, "invalid tick_ms (minimum 20)");
                return;
            }

            SimStateDto snap{};
            {
                std::lock_guard lock(state_mtx_);
                tick_ms_ = std::chrono::milliseconds{body.tick_ms};
                snap = build_sim_state_locked();
            }
            state_cv_.notify_all();
            broadcast_event("state", snap);
            res.json(snap);
        });

        http_.post("/api/sim/time", [this](const glz::request& req, glz::response& res) {
            TimeJumpRequest body{};
            if (!parse_json_body(req, res, body)) return;
            if (!body.time && !body.timestamp) {
                send_error(res, 400, "missing 'time' or 'timestamp'");
                return;
            }

            SimStateDto snap{};
            {
                std::lock_guard lock(state_mtx_);
                if (chart_.bars.empty()) {
                    send_error(res, 409, "no simulation chart loaded");
                    return;
                }
                auto parsed = parse_time_spec(body.time, body.timestamp, chart_);
                if (!parsed) {
                    send_error(res, 400, "invalid time; expected HH:MM, YYYY-MM-DD HH:MM, or unix timestamp");
                    return;
                }
                current_time_ = *parsed;
                sync_active_price_locked();
                snap = build_sim_state_locked();
            }
            state_cv_.notify_all();
            broadcast_event("state", snap);
            res.json(snap);
        });

        http_.post("/api/sim/step", [this](const glz::request& req, glz::response& res) {
            StepRequest body{};
            if (!parse_json_body(req, res, body)) return;
            const std::int64_t minutes = body.minutes.value_or(1);
            if (minutes < 1 || minutes > 10000) {
                send_error(res, 400, "invalid 'minutes' (expected 1..10000)");
                return;
            }

            SimStateDto snap{};
            bool stepped = false;
            {
                std::lock_guard lock(state_mtx_);
                if (chart_.bars.empty()) {
                    send_error(res, 409, "no simulation chart loaded");
                    return;
                }
                for (std::int64_t i = 0; i < minutes; ++i) {
                    if (!advance_one_minute_locked()) break;
                    stepped = true;
                }
                snap = build_sim_state_locked();
            }
            state_cv_.notify_all();
            broadcast_event(stepped ? "tick" : "state", snap);
            res.json(snap);
        });

        http_.stream_get("/api/sim/stream", [this](glz::request&, glz::streaming_response& res) {
            res.as_event_stream();
            auto conn = res.stream;
            if (!conn) return;

            SimStateDto snap{};
            {
                std::lock_guard lock(state_mtx_);
                snap = build_sim_state_locked();
            }

            {
                std::lock_guard lock(subs_mtx_);
                subscribers_.push_back(conn);
            }

            conn->on_disconnect([this, weak = std::weak_ptr<glz::streaming_connection_interface>(conn)]() {
                auto locked = weak.lock();
                std::lock_guard lock(subs_mtx_);
                std::erase_if(subscribers_, [&](const auto& sub) {
                    return !sub || !sub->is_open() || (locked && sub.get() == locked.get());
                });
            });

            conn->send_json_event(snap, "state");
        });

        http_.get("/api/chart", [this](const glz::request& req, glz::response& res) {
            std::optional<std::size_t> limit;
            if (auto it = req.query.find("limit"); it != req.query.end()) {
                auto parsed = parse_num<std::size_t>(it->second);
                if (!parsed || *parsed == 0) {
                    send_error(res, 400, "invalid 'limit' query parameter");
                    return;
                }
                limit = *parsed;
            }

            std::lock_guard lock(state_mtx_);
            if (chart_.bars.empty()) {
                send_error(res, 409, "no simulation chart loaded");
                return;
            }
            auto vis = bars_until(chart_, current_time_);
            res.json(make_chart_response_dto(chart_, vis, limit));
        });

        http_.get("/api/portfolio", [this](const glz::request&, glz::response& res) {
            std::lock_guard lock(state_mtx_);
            res.json(build_portfolio_dto_locked());
        });

        http_.post("/api/trade/buy", [this](const glz::request& req, glz::response& res) {
            BuyRequest body{};
            if (!parse_json_body(req, res, body)) return;
            if (body.quantity == 0) {
                send_error(res, 400, "quantity must be greater than 0");
                return;
            }

            TradeResponseDto out{};
            {
                std::lock_guard lock(state_mtx_);
                if (chart_.bars.empty()) {
                    send_error(res, 409, "no simulation chart loaded");
                    return;
                }
                const std::string symbol = body.symbol.value_or(chart_.symbol);
                double px = 0.0;
                if (symbol == chart_.symbol) {
                    auto cur_px = current_price_locked();
                    if (!cur_px) {
                        send_error(res, 409, "no bar available at current simulated time");
                        return;
                    }
                    px = *cur_px;
                } else if (auto it = last_prices_.find(symbol); it != last_prices_.end()) {
                    px = it->second;
                } else {
                    send_error(res, 409, "no price available for symbol; load its chart first");
                    return;
                }

                if (auto r = pf_.buy(symbol, body.quantity, px, current_time_); !r) {
                    send_error(res, 400, r.error());
                    return;
                }
                out.trade = make_trade_dto(pf_.trades.back(), chart_.gmtoffset);
                out.portfolio = build_portfolio_dto_locked();
            }
            broadcast_event("portfolio", out.portfolio);
            res.json(out);
        });

        http_.post("/api/trade/sell", [this](const glz::request& req, glz::response& res) {
            SellRequest body{};
            if (!parse_json_body(req, res, body)) return;

            TradeResponseDto out{};
            {
                std::lock_guard lock(state_mtx_);
                if (chart_.bars.empty()) {
                    send_error(res, 409, "no simulation chart loaded");
                    return;
                }
                const std::string symbol = body.symbol.value_or(chart_.symbol);
                double px = 0.0;
                if (symbol == chart_.symbol) {
                    auto cur_px = current_price_locked();
                    if (!cur_px) {
                        send_error(res, 409, "no bar available at current simulated time");
                        return;
                    }
                    px = *cur_px;
                } else if (auto it = last_prices_.find(symbol); it != last_prices_.end()) {
                    px = it->second;
                } else {
                    send_error(res, 409, "no price available for symbol; load its chart first");
                    return;
                }

                if (auto r = pf_.sell(symbol, px, body.quantity, current_time_); !r) {
                    send_error(res, 400, r.error());
                    return;
                }
                out.trade = make_trade_dto(pf_.trades.back(), chart_.gmtoffset);
                out.portfolio = build_portfolio_dto_locked();
            }
            broadcast_event("portfolio", out.portfolio);
            res.json(out);
        });

        http_.post("/api/portfolio/reset", [this](const glz::request& req, glz::response& res) {
            ResetPortfolioRequest body{};
            if (!parse_json_body(req, res, body)) return;
            const double initial_cash = body.cash.value_or(100000.0);
            if (initial_cash < 0.0) {
                send_error(res, 400, "cash cannot be negative");
                return;
            }

            PortfolioDto out{};
            {
                std::lock_guard lock(state_mtx_);
                pf_.reset(initial_cash);
                out = build_portfolio_dto_locked();
            }
            broadcast_event("portfolio", out);
            res.json(out);
        });

        http_.enable_openapi_spec("/openapi.json", "teeRade API", "1.0.0");
    }
};
