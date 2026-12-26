module;
#include "glaze/net/http_server.hpp"
export module server;

import std;
import client;
import data;

namespace {

std::int64_t to_epoch_seconds(std::chrono::system_clock::time_point tp) {
    return std::chrono::duration_cast<std::chrono::seconds>(tp.time_since_epoch()).count();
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

void send_error(glz::response& res, int code, std::string_view msg) {
    res.status(code).json(glz::generic{{"error", std::string{msg}}});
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
        http_.stop();
    }

    std::uint16_t port() const {
        return http_.port();
    }

private:
    glz::http_server<> http_{};
    bool routes_registered_{false};

    void register_routes() {
        if (routes_registered_) return;
        routes_registered_ = true;

        http_.enable_cors();

        http_.get("/api/health", [](const glz::request&, glz::response& res) {
            res.json(HealthResponse{
                .status = "ok",
                .loaded = false,
                .symbol = "",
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

        http_.get("/api/quote", [](const glz::request& req, glz::response& res) {
            auto sym_it = req.query.find("symbol");
            if (sym_it == req.query.end() || sym_it->second.empty()) {
                send_error(res, 400, "missing required query parameter 'symbol'");
                return;
            }
            const std::string interval = req.query.contains("interval") ? req.query.at("interval") : "1m";
            const std::string range = req.query.contains("range") ? req.query.at("range") : "5d";

            auto raw = fetch_symbol(sym_it->second, interval, range);
            if (!raw) {
                send_error(res, 502, raw.error());
                return;
            }
            auto parsed = parse_chart(*raw);
            if (!parsed) {
                send_error(res, 502, std::string{"failed to parse chart response: "} + parsed.error());
                return;
            }
            if (parsed->bars.empty()) {
                send_error(res, 404, "no historical bars returned for symbol");
                return;
            }

            std::span<const Bar> all_bars{parsed->bars.data(), parsed->bars.size()};
            res.json(make_chart_response_dto(*parsed, all_bars));
        });

        http_.enable_openapi_spec("/openapi.json", "teeRade API", "1.0.0");
    }
};
