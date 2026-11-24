#include "market/CandleCsvStore.h"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>
#include <utility>

namespace market {
namespace {

bool parseCsvLine(const std::string& line, std::vector<std::string>& fields) {
    fields.clear();
    std::stringstream stream(line);
    std::string field;
    while (std::getline(stream, field, ',')) fields.push_back(field);
    return fields.size() == 11;
}

bool parseDouble(const std::string& text, double& value) {
    char* end = nullptr;
    value = std::strtod(text.c_str(), &end);
    return end != text.c_str() && end != nullptr && *end == '\0' && std::isfinite(value);
}

bool parseInt(const std::string& text, std::int64_t& value) {
    char* end = nullptr;
    const long long parsed = std::strtoll(text.c_str(), &end, 10);
    if (end == text.c_str() || end == nullptr || *end != '\0') return false;
    value = static_cast<std::int64_t>(parsed);
    return true;
}

} // namespace

bool CandleCsvStore::save(const std::string& path, const KlineSeries& series, std::string& error) {
    error.clear();
    if (path.empty() || !series.isValid()) {
        error = "cannot save an empty path or invalid kline series";
        return false;
    }

    std::ofstream output(path, std::ios::out | std::ios::trunc);
    if (!output.is_open()) {
        error = "failed to open candle CSV for writing: " + path;
        return false;
    }

    output << "open_time_ms,open,high,low,close,volume,close_time_ms,quote_volume,"
              "trade_count,taker_buy_base_volume,taker_buy_quote_volume\n";
    output << std::setprecision(17);
    for (const auto& c : series.candles) {
        output << c.openTimeMs << ',' << c.open << ',' << c.high << ',' << c.low << ','
               << c.close << ',' << c.volume << ',' << c.closeTimeMs << ','
               << c.quoteVolume << ',' << c.tradeCount << ','
               << c.takerBuyBaseVolume << ',' << c.takerBuyQuoteVolume << '\n';
    }
    if (!output.good()) {
        error = "failed while writing candle CSV: " + path;
        return false;
    }
    return true;
}

bool CandleCsvStore::load(const std::string& path,
                          const std::string& symbol,
                          const std::string& interval,
                          KlineSeries& output,
                          std::string& error) {
    output = {};
    error.clear();
    std::ifstream input(path);
    if (!input.is_open()) {
        error = "failed to open candle CSV: " + path;
        return false;
    }

    std::string line;
    if (!std::getline(input, line) || line !=
        "open_time_ms,open,high,low,close,volume,close_time_ms,quote_volume,trade_count,taker_buy_base_volume,taker_buy_quote_volume") {
        error = "invalid candle CSV header";
        return false;
    }

    KlineSeries parsed;
    parsed.symbol = symbol;
    parsed.interval = interval;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        std::vector<std::string> fields;
        if (!parseCsvLine(line, fields)) {
            error = "invalid candle CSV row";
            return false;
        }
        Candle c;
        if (!parseInt(fields[0], c.openTimeMs) ||
            !parseDouble(fields[1], c.open) ||
            !parseDouble(fields[2], c.high) ||
            !parseDouble(fields[3], c.low) ||
            !parseDouble(fields[4], c.close) ||
            !parseDouble(fields[5], c.volume) ||
            !parseInt(fields[6], c.closeTimeMs) ||
            !parseDouble(fields[7], c.quoteVolume) ||
            !parseInt(fields[8], c.tradeCount) ||
            !parseDouble(fields[9], c.takerBuyBaseVolume) ||
            !parseDouble(fields[10], c.takerBuyQuoteVolume) ||
            !c.isValid()) {
            error = "invalid candle values in CSV";
            return false;
        }
        if (!parsed.candles.empty() && c.openTimeMs <= parsed.candles.back().openTimeMs) {
            error = "CSV candle timestamps are not strictly increasing";
            return false;
        }
        parsed.candles.push_back(c);
    }

    if (!parsed.isValid()) {
        error = "CSV does not contain a valid candle series";
        return false;
    }
    output = std::move(parsed);
    return true;
}

} // namespace market
