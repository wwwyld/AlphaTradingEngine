#include "market/BinanceKlineClient.h"
#include "utils/HttpClient.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace market {
namespace {

std::string trim(const std::string& value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

bool parseArrayFields(const std::string& row, std::vector<std::string>& fields) {
    fields.clear();
    if (row.size() < 2 || row.front() != '[' || row.back() != ']') return false;

    std::size_t i = 1;
    const std::size_t end = row.size() - 1;
    while (i < end) {
        while (i < end && std::isspace(static_cast<unsigned char>(row[i]))) ++i;
        if (i >= end) break;

        std::string token;
        if (row[i] == '"') {
            ++i;
            bool closed = false;
            while (i < end) {
                const char c = row[i++];
                if (c == '\\' && i < end) {
                    const char escaped = row[i++];
                    if (escaped == 'n') token.push_back('\n');
                    else if (escaped == 'r') token.push_back('\r');
                    else if (escaped == 't') token.push_back('\t');
                    else token.push_back(escaped);
                } else if (c == '"') {
                    closed = true;
                    break;
                } else {
                    token.push_back(c);
                }
            }
            if (!closed) return false;
        } else {
            const std::size_t start = i;
            while (i < end && row[i] != ',') ++i;
            token = trim(row.substr(start, i - start));
        }

        fields.push_back(token);
        while (i < end && std::isspace(static_cast<unsigned char>(row[i]))) ++i;
        if (i < end) {
            if (row[i] != ',') return false;
            ++i;
        }
    }
    return true;
}

bool parseNumber(const std::string& value, double& output) {
    if (value.empty()) return false;
    char* end = nullptr;
    output = std::strtod(value.c_str(), &end);
    return end != value.c_str() && end != nullptr && *end == '\0' && std::isfinite(output);
}

bool parseInt64(const std::string& value, std::int64_t& output) {
    if (value.empty()) return false;
    char* end = nullptr;
    const long long parsed = std::strtoll(value.c_str(), &end, 10);
    if (end == value.c_str() || end == nullptr || *end != '\0') return false;
    output = static_cast<std::int64_t>(parsed);
    return true;
}

bool splitRows(const std::string& json, std::vector<std::string>& rows) {
    rows.clear();
    std::size_t i = 0;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    if (i >= json.size() || json[i++] != '[') return false;

    while (i < json.size()) {
        while (i < json.size() && (std::isspace(static_cast<unsigned char>(json[i])) || json[i] == ',')) ++i;
        if (i < json.size() && json[i] == ']') return true;
        if (i >= json.size() || json[i] != '[') return false;

        const std::size_t start = i;
        int depth = 0;
        bool inString = false;
        bool escaped = false;
        for (; i < json.size(); ++i) {
            const char c = json[i];
            if (inString) {
                if (escaped) escaped = false;
                else if (c == '\\') escaped = true;
                else if (c == '"') inString = false;
                continue;
            }
            if (c == '"') inString = true;
            else if (c == '[') ++depth;
            else if (c == ']') {
                --depth;
                if (depth == 0) {
                    ++i;
                    rows.push_back(json.substr(start, i - start));
                    break;
                }
            }
        }
        if (depth != 0 || inString) return false;
    }
    return false;
}

bool validSymbol(const std::string& symbol) {
    if (symbol.empty() || symbol.size() > 32) return false;
    return std::all_of(symbol.begin(), symbol.end(), [](unsigned char c) {
        return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    });
}

bool supportedInterval(const std::string& interval) {
    static const std::vector<std::string> supported{
        "1m", "3m", "5m", "15m", "30m", "1h", "2h", "4h", "6h",
        "8h", "12h", "1d", "3d", "1w", "1M"
    };
    return std::find(supported.begin(), supported.end(), interval) != supported.end();
}

} // namespace

bool Candle::isValid() const {
    return openTimeMs >= 0 && closeTimeMs >= openTimeMs &&
           std::isfinite(open) && std::isfinite(high) &&
           std::isfinite(low) && std::isfinite(close) &&
           std::isfinite(volume) && std::isfinite(quoteVolume) &&
           std::isfinite(takerBuyBaseVolume) && std::isfinite(takerBuyQuoteVolume) &&
           open > 0.0 && high > 0.0 && low > 0.0 && close > 0.0 &&
           high >= low && high >= open && high >= close &&
           low <= open && low <= close && volume >= 0.0 &&
           quoteVolume >= 0.0 && tradeCount >= 0 &&
           takerBuyBaseVolume >= 0.0 && takerBuyQuoteVolume >= 0.0;
}

bool KlineSeries::hasContinuousTimestamps() const {
    if (candles.empty()) return false;
    if (interval.size() < 2) return false;
    const char unit = interval.back();
    const std::string countText = interval.substr(0, interval.size() - 1);
    char* end = nullptr;
    const long long count = std::strtoll(countText.c_str(), &end, 10);
    if (end == countText.c_str() || !end || *end != '\0' || count <= 0) return false;
    std::int64_t unitMs = 0;
    if (unit == 'm') unitMs = 60LL * 1000LL;
    else if (unit == 'h') unitMs = 60LL * 60LL * 1000LL;
    else if (unit == 'd') unitMs = 24LL * 60LL * 60LL * 1000LL;
    else if (unit == 'w') unitMs = 7LL * 24LL * 60LL * 60LL * 1000LL;
    else return false; // Calendar month intervals are intentionally not approximated.
    if (count > std::numeric_limits<std::int64_t>::max() / unitMs) return false;
    const std::int64_t expected = count * unitMs;
    for (std::size_t i = 1; i < candles.size(); ++i) {
        if (candles[i].openTimeMs - candles[i - 1].openTimeMs != expected) return false;
    }
    return true;
}

bool KlineSeries::isValid() const {
    if (symbol.empty() || interval.empty() || candles.empty()) return false;
    for (std::size_t i = 0; i < candles.size(); ++i) {
        if (!candles[i].isValid()) return false;
        if (i > 0 && candles[i].openTimeMs <= candles[i - 1].openTimeMs) return false;
    }
    return true;
}

bool BinanceKlineClient::parseResponse(const std::string& json,
                                       const std::string& symbol,
                                       const std::string& interval,
                                       KlineSeries& output,
                                       std::string& error) {
    output = {};
    error.clear();
    if (!validSymbol(symbol) || !supportedInterval(interval)) {
        error = "invalid symbol or unsupported interval";
        return false;
    }

    std::vector<std::string> rows;
    if (!splitRows(json, rows)) {
        error = "invalid Binance kline JSON array; response prefix: " + json.substr(0, 240);
        return false;
    }

    KlineSeries parsed;
    parsed.symbol = symbol;
    parsed.interval = interval;
    parsed.candles.reserve(rows.size());

    for (const auto& row : rows) {
        std::vector<std::string> fields;
        if (!parseArrayFields(row, fields) || fields.size() < 11) {
            error = "malformed kline row: expected at least 11 fields";
            return false;
        }

        Candle candle;
        if (!parseInt64(fields[0], candle.openTimeMs) ||
            !parseNumber(fields[1], candle.open) ||
            !parseNumber(fields[2], candle.high) ||
            !parseNumber(fields[3], candle.low) ||
            !parseNumber(fields[4], candle.close) ||
            !parseNumber(fields[5], candle.volume) ||
            !parseInt64(fields[6], candle.closeTimeMs) ||
            !parseNumber(fields[7], candle.quoteVolume) ||
            !parseInt64(fields[8], candle.tradeCount) ||
            !parseNumber(fields[9], candle.takerBuyBaseVolume) ||
            !parseNumber(fields[10], candle.takerBuyQuoteVolume)) {
            error = "kline row contains an invalid numeric field";
            return false;
        }
        if (!candle.isValid()) {
            error = "kline row failed OHLCV validation";
            return false;
        }
        if (!parsed.candles.empty() &&
            candle.openTimeMs <= parsed.candles.back().openTimeMs) {
            error = "kline timestamps are not strictly increasing";
            return false;
        }
        parsed.candles.push_back(candle);
    }

    if (parsed.candles.empty()) {
        error = "Binance returned no klines";
        return false;
    }
    output = std::move(parsed);
    return true;
}

KlineFetchResult BinanceKlineClient::fetch(const std::string& symbol,
                                           const std::string& interval,
                                           std::size_t limit) const {
    KlineFetchResult result;
    if (!validSymbol(symbol) || !supportedInterval(interval) || limit == 0 || limit > 1500) {
        result.error = "invalid request: limit must be 1..1500 and interval must be supported";
        return result;
    }

    const std::string url = "https://fapi.binance.com/fapi/v1/klines?symbol=" +
                            symbol + "&interval=" + interval +
                            "&limit=" + std::to_string(limit);
    const std::string response = HttpClient::get(url);
    if (response.empty()) {
        result.error = "empty response from Binance futures market-data endpoint";
        return result;
    }
    result.ok = parseResponse(response, symbol, interval, result.series, result.error);
    return result;
}


KlineFetchResult BinanceKlineClient::fetchHistorical(const std::string& symbol,
                                                       const std::string& interval,
                                                       std::int64_t startTimeMs,
                                                       std::int64_t endTimeMs) const {
    KlineFetchResult result;
    if (!validSymbol(symbol) || !supportedInterval(interval) ||
        startTimeMs < 0 || endTimeMs <= startTimeMs) {
        result.error = "invalid historical request range";
        return result;
    }

    constexpr std::size_t pageLimit = 1500;
    constexpr std::size_t maxPages = 10000;
    std::int64_t cursor = startTimeMs;
    bool reachedEnd = false;
    result.series.symbol = symbol;
    result.series.interval = interval;

    for (std::size_t page = 0; page < maxPages && cursor <= endTimeMs; ++page) {
        const std::string url = "https://fapi.binance.com/fapi/v1/klines?symbol=" +
            symbol + "&interval=" + interval + "&startTime=" +
            std::to_string(cursor) + "&endTime=" + std::to_string(endTimeMs) +
            "&limit=" + std::to_string(pageLimit);
        const std::string response = HttpClient::get(url);
        if (response.empty()) {
            result.error = "empty response while downloading historical klines at cursor " +
                           std::to_string(cursor);
            return result;
        }

        KlineSeries pageSeries;
        std::string parseError;
        if (!parseResponse(response, symbol, interval, pageSeries, parseError)) {
            result.error = "historical kline page parse failed: " + parseError;
            return result;
        }

        const auto previousSize = result.series.candles.size();
        for (const auto& candle : pageSeries.candles) {
            if (candle.openTimeMs < startTimeMs || candle.openTimeMs > endTimeMs) continue;
            if (!result.series.candles.empty() &&
                candle.openTimeMs <= result.series.candles.back().openTimeMs) continue;
            result.series.candles.push_back(candle);
        }
        if (result.series.candles.size() == previousSize) { reachedEnd = true; break; }

        const auto lastOpenTime = result.series.candles.back().openTimeMs;
        if (lastOpenTime >= endTimeMs || pageSeries.candles.size() < pageLimit) { reachedEnd = true; break; }
        if (lastOpenTime == std::numeric_limits<std::int64_t>::max()) {
            result.error = "historical pagination timestamp overflow";
            return result;
        }
        cursor = lastOpenTime + 1;
    }
    if (!reachedEnd && cursor <= endTimeMs) {
        result.error = "historical download exceeded maximum pagination pages; refusing partial dataset";
        return result;
    }

    if (result.series.candles.empty()) {
        result.error = "no historical klines returned for requested range";
        return result;
    }
    if (!result.series.isValid()) {
        result.error = "historical kline series failed validation";
        return result;
    }
    result.ok = true;
    return result;
}

} // namespace market
