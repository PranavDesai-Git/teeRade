module;
#include "glaze.hpp"
export module data;
import std;

struct TradingPeriodWire {
    std::string timezone{};
    std::int64_t start = 0;
    std::int64_t end = 0;
    std::int64_t gmtoffset = 0;
};

struct MetaCurrentTradingPeriodWire {
    TradingPeriodWire pre{};
    TradingPeriodWire regular{};
    TradingPeriodWire post{};
};

struct MetaWire {
    std::string currency{};
    std::string symbol{};
    std::string exchangeName{};
    std::string fullExchangeName{};
    std::string instrumentType{};

    bool isCMEFuture = false;
    bool hasPrePostMarketData = false;

    std::int64_t firstTradeDate = 0;
    std::int64_t regularMarketTime = 0;
    std::int64_t gmtoffset = 0;

    std::string timezone{};
    std::string exchangeTimezoneName{};

    double regularMarketPrice = 0.0;
    double regularMarketChangePercent = 0.0;
    double fulldayPrice = 0.0;
    double fulldayChange = 0.0;
    double fulldayChangePercent = 0.0;
    double chartPreviousClose = 0.0;

    double fiftyTwoWeekHigh = 0.0;
    double fiftyTwoWeekLow = 0.0;
    double regularMarketDayHigh = 0.0;
    double regularMarketDayLow = 0.0;
    std::int64_t regularMarketVolume = 0;

    std::string longName{};
    std::string shortName{};

    std::size_t priceHint = 2;

    MetaCurrentTradingPeriodWire currentTradingPeriod{};
    std::string dataGranularity{};
    std::string range{};

    std::vector<std::string> validRanges{};
};

struct QuoteWire {
    std::vector<std::optional<double>> open{};
    std::vector<std::optional<double>> high{};
    std::vector<std::optional<double>> low{};
    std::vector<std::optional<double>> close{};
    std::vector<std::optional<std::int64_t>> volume{};
};

struct AdjCloseWire {
    std::vector<std::optional<double>> adjclose{};
};

struct IndicatorsWire {
    std::vector<QuoteWire> quote{};
    std::vector<AdjCloseWire> adjclose{};
};

struct ResultWire {
    MetaWire meta{};
    std::vector<std::int64_t> timestamp{};
    IndicatorsWire indicators{};
};

struct ChartWire {
    std::vector<ResultWire> result{};
};

struct Wire {
    ChartWire chart{};
};

export struct Bar {
    std::int64_t timestamp = 0;
    double open = 0.0;
    double high = 0.0;
    double low = 0.0;
    double close = 0.0;
    double adjclose = 0.0;
    std::int64_t volume = 0;
};

export struct Data {
    std::string currency{};
    std::string symbol{};
    std::string fullExchangeName{};
    std::string instrumentType{};
    std::int64_t gmtoffset = 0;
    std::string timezone{};
    std::string exchangeTimezoneName{};

    double regularMarketPrice = 0.0;
    double regularMarketChangePercent = 0.0;
    double fulldayPrice = 0.0;
    double fulldayChange = 0.0;
    double fulldayChangePercent = 0.0;
    double chartPreviousClose = 0.0;
    double fiftyTwoWeekHigh = 0.0;
    double fiftyTwoWeekLow = 0.0;
    double regularMarketDayHigh = 0.0;
    double regularMarketDayLow = 0.0;
    std::int64_t regularMarketVolume = 0;

    std::vector<Bar> bars{};
};

export std::string format_utc_offset(std::int64_t offset_sec) {
    if (offset_sec == 0) {
        return "UTC";
    }
    const char sign = offset_sec < 0 ? '-' : '+';
    const std::int64_t abs_sec = offset_sec < 0 ? -offset_sec : offset_sec;
    const auto hours = abs_sec / 3600;
    const auto mins = (abs_sec % 3600) / 60;
    return std::format("UTC{}{:02}:{:02}", sign, hours, mins);
}

export Data parse_chart(std::string_view json) {
    std::string buf(json);
    Wire wire{};
    auto ec = glz::read<glz::opts{.error_on_unknown_keys = false}>(wire, buf);
    if (ec) {
        std::println(stderr, "Glaze parse error: {}", glz::format_error(ec, buf));
        std::abort();
    }

    Data out{};
    if (wire.chart.result.empty()) {
        return out;
    }

    const auto& r = wire.chart.result[0];
    const auto& m = r.meta;

    out.currency = m.currency;
    out.symbol = m.symbol;
    out.fullExchangeName = m.fullExchangeName;
    out.instrumentType = m.instrumentType;
    out.gmtoffset = m.gmtoffset;
    out.timezone = m.timezone;
    out.exchangeTimezoneName = m.exchangeTimezoneName;
    out.regularMarketPrice = m.regularMarketPrice;
    out.regularMarketChangePercent = m.regularMarketChangePercent;
    out.fulldayPrice = m.fulldayPrice;
    out.fulldayChange = m.fulldayChange;
    out.fulldayChangePercent = m.fulldayChangePercent;
    out.chartPreviousClose = m.chartPreviousClose;
    out.fiftyTwoWeekHigh = m.fiftyTwoWeekHigh;
    out.fiftyTwoWeekLow = m.fiftyTwoWeekLow;
    out.regularMarketDayHigh = m.regularMarketDayHigh;
    out.regularMarketDayLow = m.regularMarketDayLow;
    out.regularMarketVolume = m.regularMarketVolume;

    const auto n = r.timestamp.size();
    out.bars.reserve(n);

    const QuoteWire* q = r.indicators.quote.empty() ? nullptr : &r.indicators.quote[0];
    const AdjCloseWire* adj = r.indicators.adjclose.empty() ? nullptr : &r.indicators.adjclose[0];

    for (std::size_t i = 0; i < n; ++i) {
        Bar b{};
        b.timestamp = r.timestamp[i];
        if (!q) continue;
        if (i < q->open.size() && q->open[i])   b.open = *q->open[i];
        else continue;
        if (i < q->high.size() && q->high[i])   b.high = *q->high[i];
        else continue;
        if (i < q->low.size() && q->low[i])    b.low = *q->low[i];
        else continue;
        if (i < q->close.size() && q->close[i])  b.close = *q->close[i];
        else continue;
        if (i < q->volume.size()) b.volume = q->volume[i].value_or(0);
        b.adjclose = b.close;
        if (adj && i < adj->adjclose.size() && adj->adjclose[i]) b.adjclose = *adj->adjclose[i];
        out.bars.push_back(b);
    }

    return out;
}

export std::string to_string(const Data& d, std::size_t max_bars = 10) {
    std::string out;
    out.reserve(512 + std::min(d.bars.size(), max_bars) * 96);

    const std::string tz = std::format("{} ({})", d.timezone, format_utc_offset(d.gmtoffset));
    const std::string price = std::format("{:.2f} ({:+.3f}%) {}", d.regularMarketPrice, d.regularMarketChangePercent, d.currency);
    const std::string fullday = std::format("{:.2f} ({:+.2f}, {:+.3f}%)", d.fulldayPrice, d.fulldayChange, d.fulldayChangePercent);
    const std::string w52 = std::format("{:.2f} - {:.2f}", d.fiftyTwoWeekLow, d.fiftyTwoWeekHigh);
    const std::string day = std::format("{:.2f} - {:.2f}", d.regularMarketDayLow, d.regularMarketDayHigh);
    const std::string prev = std::format("{:.2f}", d.chartPreviousClose);
    const std::string vol = std::format("{}", d.regularMarketVolume);
    const std::string exch = std::format("{} / {}", d.fullExchangeName, d.instrumentType);

    out += "+------------------+--------------------------------------+\n";
    out += std::format("| {:<16} | {:<36} |\n", "Symbol", d.symbol);
    out += std::format("| {:<16} | {:<36} |\n", "Exchange / Type", exch);
    out += std::format("| {:<16} | {:<36} |\n", "Timezone", tz);
    out += std::format("| {:<16} | {:<36} |\n", "Price", price);
    out += std::format("| {:<16} | {:<36} |\n", "Fullday", fullday);
    out += std::format("| {:<16} | {:<36} |\n", "Chart Prev Close", prev);
    out += std::format("| {:<16} | {:<36} |\n", "52W Range", w52);
    out += std::format("| {:<16} | {:<36} |\n", "Day Range", day);
    out += std::format("| {:<16} | {:<36} |\n", "Market Volume", vol);
    out += "+------------------+--------------------------------------+\n";

    if (!d.bars.empty()) {
        out += "\n+-----+------------+---------+---------+---------+---------+---------+------------+\n";
        out += "| #   | Timestamp  | Open    | High    | Low     | Close   | Adj     | Volume     |\n";
        out += "+-----+------------+---------+---------+---------+---------+---------+------------+\n";

        const std::size_t count = std::min(d.bars.size(), max_bars);
        for (std::size_t i = 0; i < count; ++i) {
            const auto& b = d.bars[i];
            out += std::format(
                "| {:<3} | {:<10} | {:>7.2f} | {:>7.2f} | {:>7.2f} | {:>7.2f} | {:>7.2f} | {:>10} |\n",
                i, b.timestamp, b.open, b.high, b.low, b.close, b.adjclose, b.volume
            );
        }
        out += "+-----+------------+---------+---------+---------+---------+---------+------------+\n";

        if (d.bars.size() > count) {
            out += std::format("... {} more bars\n", d.bars.size() - count);
        }
    }

    return out;
}


struct Quote {
    std::string exchange;
    std::string shortname;
    std::string quoteType;
    std::string symbol;
    std::string index;
    double score{};
    std::string typeDisp;
    std::string longname;
    std::string exchDisp;
    std::string sector;
    std::string sectorDisp;
    std::string industry;
    std::string industryDisp;
    bool dispSecIndFlag{};
    bool isYahooFinance{};
};

struct YahooSearchResponse {
    std::vector<std::string> explains;
    int count{};
    std::vector<Quote> quotes;
    std::vector<std::string> news;
    std::vector<std::string> nav;
    std::vector<std::string> lists;
    std::vector<std::string> researchReports;
    std::vector<std::string> screenerFieldResults;
    int totalTime{};
    int timeTakenForQuotes{};
    int timeTakenForNews{};
    int timeTakenForAlgowatchlist{};
    int timeTakenForPredefinedScreener{};
    int timeTakenForCrunchbase{};
    int timeTakenForNav{};
    int timeTakenForResearchReports{};
    int timeTakenForQuestions{};
    int timeTakenForScreenerField{};
    int timeTakenForCulturalAssets{};
    int timeTakenForSearchLists{};
};

export YahooSearchResponse parse_search_response(std::string_view json) {
    std::string buf(json);
    YahooSearchResponse out{};
    auto ec = glz::read<glz::opts{.error_on_unknown_keys = false}>(out, buf);
    if (ec) {
        std::println(stderr, "Glaze parse error: {}", glz::format_error(ec, buf));
        std::abort();
    }
    return out;
}

export std::string to_string(const YahooSearchResponse& r, std::size_t max_quotes = 10) {
    std::string out;
    const std::size_t count = std::min(r.quotes.size(), max_quotes);
    out.reserve(512 + count * 160);

    const std::string timings = std::format(
        "total={}ms quotes={}ms nav={}ms algo={}ms scr={}ms",
        r.totalTime,
        r.timeTakenForQuotes,
        r.timeTakenForNav,
        r.timeTakenForAlgowatchlist,
        r.timeTakenForPredefinedScreener
    );

    out += "+------------------+-----------------------------------------------------------------------+\n";
    out += std::format("| {:<16} | {:<69} |\n", "Count", r.count);
    out += std::format("| {:<16} | {:<69} |\n", "Quotes Returned", r.quotes.size());
    out += std::format("| {:<16} | {:<69} |\n", "Timings", timings);
    out += "+------------------+-----------------------------------------------------------------------+\n";

    if (!r.quotes.empty()) {
        out += "\n+-----+--------------+----------------------+----------+------------+----------------------+-------------------------------------+\n";
        out += "| #   | Symbol       | Name                 | Exchange | Score      | Sector               | Industry                            |\n";
        out += "+-----+--------------+----------------------+----------+------------+----------------------+-------------------------------------+\n";

        for (std::size_t i = 0; i < count; ++i) {
            const auto& q = r.quotes[i];
            const std::string name = q.longname.empty() ? q.shortname : q.longname;
            const std::string exch = q.exchDisp.empty() ? q.exchange : q.exchDisp;
            out += std::format(
                "| {:<3} | {:<12} | {:<20.20} | {:<8.8} | {:>10.1f} | {:<20.20} | {:<35.35} |\n",
                i, q.symbol, name, exch, q.score, q.sectorDisp, q.industryDisp
            );
        }
        out += "+-----+--------------+----------------------+----------+------------+----------------------+-------------------------------------+\n";

        if (r.quotes.size() > count) {
            out += std::format("... {} more quotes\n", r.quotes.size() - count);
        }
    }

    return out;
}
