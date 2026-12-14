#pragma once

#include "market/Candle.h"
#include "utils/SimpleJson.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <regex>
#include <string>

namespace exchange {

struct BinanceKlineEvent {
    std::string symbol;
    std::string interval;
    market::Candle candle;
    std::int64_t eventTimeMs = 0;
    bool closed = false;
};

namespace websocket_detail {
inline std::optional<std::string> objectForKey(const std::string& json, const std::string& key) {
    const std::regex keyPattern(std::string("\"") + key + "\"\\s*:\\s*\\{");
    std::smatch match;
    if (!std::regex_search(json, match, keyPattern)) return std::nullopt;
    std::size_t pos = static_cast<std::size_t>(match.position() + match.length() - 1);
    std::size_t start = pos;
    int depth = 0;
    bool quoted = false, escaped = false;
    for (; pos < json.size(); ++pos) {
        const char ch = json[pos];
        if (quoted) {
            if (escaped) escaped = false;
            else if (ch == '\\') escaped = true;
            else if (ch == '"') quoted = false;
            continue;
        }
        if (ch == '"') quoted = true;
        else if (ch == '{') ++depth;
        else if (ch == '}' && --depth == 0) return json.substr(start, pos - start + 1);
    }
    return std::nullopt;
}
inline std::optional<bool> boolForKey(const std::string& json, const std::string& key) {
    const std::regex pattern(std::string("\"") + key + "\"\\s*:\\s*(true|false)");
    std::smatch match;
    if (!std::regex_search(json, match, pattern)) return std::nullopt;
    return match[1].str() == "true";
}
inline std::optional<double> number(const std::string& json, const std::string& key) {
    // Binance encodes kline OHLCV values as JSON strings (for example "c":"65000").
    const std::regex pattern(std::string("\\\"") + key + "\\\"\\s*:\\s*\\\"?(-?\\d+(?:\\.\\d+)?)\\\"?");
    std::smatch match;
    if (!std::regex_search(json, match, pattern) || match.size() < 2) return std::nullopt;
    try {
        const double value = std::stod(match[1].str());
        if (!std::isfinite(value)) return std::nullopt;
        return value;
    } catch (...) {
        return std::nullopt;
    }
}
inline std::optional<long long> integer(const std::string& json, const std::string& key) {
    return SimpleJson::extractInt64(json, key);
}
} // namespace websocket_detail

inline std::optional<BinanceKlineEvent> parseBinanceWebSocketKline(const std::string& payload) {
    // Combined-stream and single-stream payloads both contain the event fields
    // at the top level or inside the data object. Search the original payload
    // directly so nested-object extraction is only needed for the kline object.
    const std::string& envelope = payload;
    const auto eventType = SimpleJson::extractString(envelope, "e");
    if (!eventType || *eventType != "kline") return std::nullopt;
    const auto kline = websocket_detail::objectForKey(envelope, "k");
    if (!kline) return std::nullopt;

    BinanceKlineEvent event;
    const auto symbol = SimpleJson::extractString(*kline, "s");
    const auto interval = SimpleJson::extractString(*kline, "i");
    const auto openTime = websocket_detail::integer(*kline, "t");
    const auto closeTime = websocket_detail::integer(*kline, "T");
    const auto open = websocket_detail::number(*kline, "o");
    const auto high = websocket_detail::number(*kline, "h");
    const auto low = websocket_detail::number(*kline, "l");
    const auto close = websocket_detail::number(*kline, "c");
    const auto volume = websocket_detail::number(*kline, "v");
    const auto closed = websocket_detail::boolForKey(*kline, "x");
    const auto eventTime = websocket_detail::integer(envelope, "E");

    if (!symbol || *symbol != "BTCUSDT" || !interval ||
        (*interval != "15m" && *interval != "1h" && *interval != "4h") ||
        !openTime || !closeTime || !open || !high || !low || !close ||
        !volume || !closed || !eventTime || *eventTime <= 0) return std::nullopt;

    event.symbol = *symbol;
    event.interval = *interval;
    event.eventTimeMs = *eventTime;
    event.closed = *closed;
    event.candle.openTimeMs = *openTime;
    event.candle.closeTimeMs = *closeTime;
    event.candle.open = *open;
    event.candle.high = *high;
    event.candle.low = *low;
    event.candle.close = *close;
    event.candle.volume = *volume;

    market::KlineSeries validation{event.symbol, event.interval, {event.candle}};
    if (!validation.isValid() || event.candle.closeTimeMs < event.candle.openTimeMs)
        return std::nullopt;
    return event;
}

} // namespace exchange
