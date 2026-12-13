#pragma once

#include "market/Candle.h"

#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace exchange {

inline std::string trimKlineToken(std::string token) {
    const auto first = token.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = token.find_last_not_of(" \t\r\n");
    token = token.substr(first, last - first + 1);
    if (token.size() >= 2 && token.front() == '"' && token.back() == '"')
        token = token.substr(1, token.size() - 2);
    return token;
}

inline bool parseKlineInteger(const std::string& token, std::int64_t& value) {
    try {
        const auto text = trimKlineToken(token);
        std::size_t used = 0;
        const auto parsed = std::stoll(text, &used);
        if (used != text.size()) return false;
        value = parsed;
        return true;
    } catch (...) { return false; }
}

inline bool parseKlineNumber(const std::string& token, double& value) {
    try {
        const auto text = trimKlineToken(token);
        std::size_t used = 0;
        const auto parsed = std::stod(text, &used);
        if (used != text.size() || !std::isfinite(parsed)) return false;
        value = parsed;
        return true;
    } catch (...) { return false; }
}

inline market::KlineSeries parseBinanceKlines(const std::string& symbol,
                                               const std::string& interval,
                                               const std::string& raw) {
    market::KlineSeries result;
    result.symbol = symbol;
    result.interval = interval;
    if (symbol.empty() || interval.empty() || raw.empty()) return result;

    std::size_t pos = raw.find_first_not_of(" \t\r\n");
    if (pos == std::string::npos || raw[pos] != '[') return result;
    ++pos;

    while (pos < raw.size()) {
        while (pos < raw.size() &&
               (std::isspace(static_cast<unsigned char>(raw[pos])) || raw[pos] == ',')) ++pos;
        if (pos >= raw.size() || raw[pos] == ']') break;
        if (raw[pos] != '[') return market::KlineSeries{symbol, interval, {}};
        ++pos;

        std::vector<std::string> fields;
        std::string token;
        bool inString = false;
        bool escaped = false;
        bool rowClosed = false;

        for (; pos < raw.size(); ++pos) {
            const char ch = raw[pos];
            if (inString) {
                token.push_back(ch);
                if (escaped) escaped = false;
                else if (ch == '\\') escaped = true;
                else if (ch == '"') inString = false;
                continue;
            }
            if (ch == '"') { inString = true; token.push_back(ch); continue; }
            if (ch == ',') { fields.push_back(trimKlineToken(token)); token.clear(); continue; }
            if (ch == ']') {
                fields.push_back(trimKlineToken(token));
                token.clear();
                rowClosed = true;
                ++pos;
                break;
            }
            token.push_back(ch);
        }

        if (!rowClosed || fields.size() < 7)
            return market::KlineSeries{symbol, interval, {}};

        market::Candle candle;
        if (!parseKlineInteger(fields[0], candle.openTimeMs) ||
            !parseKlineNumber(fields[1], candle.open) ||
            !parseKlineNumber(fields[2], candle.high) ||
            !parseKlineNumber(fields[3], candle.low) ||
            !parseKlineNumber(fields[4], candle.close) ||
            !parseKlineNumber(fields[5], candle.volume) ||
            !parseKlineInteger(fields[6], candle.closeTimeMs))
            return market::KlineSeries{symbol, interval, {}};

        result.candles.push_back(candle);
    }

    const auto closing = raw.find(']', pos);
    if (closing == std::string::npos || !result.isValid())
        return market::KlineSeries{symbol, interval, {}};
    return result;
}


inline market::KlineSeries retainClosedKlines(const market::KlineSeries& source,
                                               std::int64_t serverTimeMs) {
    market::KlineSeries closed;
    closed.symbol = source.symbol;
    closed.interval = source.interval;
    if (!source.isValid() || serverTimeMs <= 0) return closed;
    for (const auto& candle : source.candles) {
        if (candle.closeTimeMs < serverTimeMs) closed.candles.push_back(candle);
    }
    return closed;
}

inline std::int64_t klineIntervalDurationMs(const std::string& interval) {
    if (interval == "15m") return 15LL * 60 * 1000;
    if (interval == "1h") return 60LL * 60 * 1000;
    if (interval == "4h") return 4LL * 60 * 60 * 1000;
    return 0;
}

} // namespace exchange
