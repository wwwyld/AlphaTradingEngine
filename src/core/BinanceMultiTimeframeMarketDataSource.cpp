#include "core/BinanceMultiTimeframeMarketDataSource.h"
#include "core/BinanceMarkPriceSource.h"
#include "utils/HttpClient.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <thread>

namespace {
std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}
bool parseNumber(const std::string& text, double& value) {
    if (text.empty()) return false;
    char* end = nullptr;
    value = std::strtod(text.c_str(), &end);
    return end != text.c_str() && end && *end == '\0' && std::isfinite(value);
}
bool parseInt64(const std::string& text, std::int64_t& value) {
    try {
        std::size_t used = 0;
        value = std::stoll(text, &used);
        return used == text.size();
    } catch (...) { return false; }
}
bool parseRow(const std::string& row, Candle& candle) {
    if (row.size() < 2 || row.front() != '[' || row.back() != ']') return false;
    std::vector<std::string> fields;
    std::size_t i = 1;
    while (i + 1 < row.size()) {
        while (i + 1 < row.size() && (std::isspace(static_cast<unsigned char>(row[i])) || row[i] == ','))
            ++i;
        if (i + 1 >= row.size()) break;
        std::string field;
        if (row[i] == '"') {
            ++i;
            const auto end = row.find('"', i);
            if (end == std::string::npos) return false;
            field = row.substr(i, end - i);
            i = end + 1;
        } else {
            const auto end = row.find_first_of(",]", i);
            if (end == std::string::npos) return false;
            field = trim(row.substr(i, end - i));
            i = end;
        }
        fields.push_back(field);
        while (i + 1 < row.size() && std::isspace(static_cast<unsigned char>(row[i]))) ++i;
        if (i + 1 < row.size() && row[i] == ',') ++i;
    }
    if (fields.size() < 7) return false;
    if (!parseInt64(fields[0], candle.openTimeMs) ||
        !parseNumber(fields[1], candle.open) ||
        !parseNumber(fields[2], candle.high) ||
        !parseNumber(fields[3], candle.low) ||
        !parseNumber(fields[4], candle.close) ||
        !parseNumber(fields[5], candle.volume) ||
        !parseInt64(fields[6], candle.closeTimeMs)) return false;
    return candle.openTimeMs > 0 && candle.closeTimeMs >= candle.openTimeMs &&
           candle.volume >= 0.0 && candle.open > 0.0 && candle.high >= std::max(candle.open, candle.close) &&
           candle.low <= std::min(candle.open, candle.close) && candle.low > 0.0;
}
}

BinanceMultiTimeframeMarketDataSource::BinanceMultiTimeframeMarketDataSource(
    std::string symbol, std::chrono::milliseconds pollInterval)
    : symbol_(std::move(symbol)), pollInterval_(pollInterval) {}

bool BinanceMultiTimeframeMarketDataSource::start() {
    error_.clear();
    if (symbol_ != "BTCUSDT") {
        error_ = "unsupported_symbol:only_BTCUSDT_is_enabled";
        return false;
    }
    if (pollInterval_.count() < 1000 || pollInterval_.count() > 60000) {
        error_ = "invalid_poll_interval_ms:expected_1000_to_60000";
        return false;
    }
    started_ = true;
    firstPoll_ = true;
    return true;
}

std::optional<MarketData> BinanceMultiTimeframeMarketDataSource::next() {
    if (!started_) {
        error_ = "market_data_source_not_started";
        return std::nullopt;
    }
    if (!firstPoll_) std::this_thread::sleep_until(lastPoll_ + pollInterval_);
    firstPoll_ = false;
    lastPoll_ = std::chrono::steady_clock::now();

    const auto premium = HttpClient::get(
        "https://fapi.binance.com/fapi/v1/premiumIndex?symbol=" + symbol_);
    MarketData data;
    if (!BinanceMarkPriceSource::parseResponse(premium, symbol_, data, error_)) {
        started_ = false;
        return std::nullopt;
    }
    if (!fetchInterval("15m", data.candles15m) ||
        !fetchInterval("1h", data.candles1h) ||
        !fetchInterval("4h", data.candles4h)) {
        started_ = false;
        return std::nullopt;
    }

    const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto filterClosed = [nowMs](std::vector<Candle>& candles) {
        candles.erase(std::remove_if(candles.begin(), candles.end(),
            [nowMs](const Candle& c) { return c.closeTimeMs >= nowMs; }), candles.end());
    };
    filterClosed(data.candles15m);
    filterClosed(data.candles1h);
    filterClosed(data.candles4h);
    if (data.candles15m.size() < 30 || data.candles1h.size() < 50 || data.candles4h.size() < 50) {
        error_ = "insufficient_closed_candles_for_multitimeframe_strategy";
        started_ = false;
        return std::nullopt;
    }
    if (!hasRecentClosedCandle(data.candles15m, nowMs, 15 * 60 * 1000) ||
        !hasRecentClosedCandle(data.candles1h, nowMs, 60 * 60 * 1000) ||
        !hasRecentClosedCandle(data.candles4h, nowMs, 4 * 60 * 60 * 1000)) {
        error_ = "stale_multitimeframe_candles";
        started_ = false;
        return std::nullopt;
    }
    const auto nowSec = nowMs / 1000;
    if (!BinanceMarkPriceSource::isFreshTimestamp(data.timestamp, nowSec, 10)) {
        error_ = "stale_or_future_mark_price_timestamp";
        started_ = false;
        return std::nullopt;
    }
    return data;
}

std::string BinanceMultiTimeframeMarketDataSource::lastError() const { return error_; }\n\nbool BinanceMultiTimeframeMarketDataSource::hasRecentClosedCandle(\n    const std::vector<Candle>& candles, std::int64_t nowMs, std::int64_t intervalMs, std::int64_t graceMs) {\n    if (candles.empty() || nowMs <= 0 || intervalMs <= 0 || graceMs < 0) return false;\n    const auto closeTime = candles.back().closeTimeMs;\n    return closeTime > 0 && closeTime < nowMs && nowMs - closeTime <= intervalMs + graceMs;\n}

bool BinanceMultiTimeframeMarketDataSource::fetchInterval(
    const std::string& interval, std::vector<Candle>& candles) {
    const std::string url = "https://fapi.binance.com/fapi/v1/klines?symbol=" +
        symbol_ + "&interval=" + interval + "&limit=100";
    const auto response = HttpClient::get(url);
    if (!parseKlines(response, candles, error_)) {
        error_ = "binance_klines_" + interval + "_invalid_response:" + error_;
        return false;
    }
    return true;
}

bool BinanceMultiTimeframeMarketDataSource::parseKlines(
    const std::string& json, std::vector<Candle>& candles, std::string& error) {
    candles.clear();
    const auto first = json.find('[');
    const auto last = json.find_last_of(']');
    if (first == std::string::npos || last == std::string::npos || last <= first) {
        error = "expected_json_array";
        return false;
    }
    std::size_t i = first + 1;
    while (i < last) {
        while (i < last && (std::isspace(static_cast<unsigned char>(json[i])) || json[i] == ','))
            ++i;
        if (i >= last) break;
        if (json[i] != '[') {
            error = "expected_kline_row_array";
            candles.clear();
            return false;
        }
        const auto rowStart = i;
        bool quoted = false;
        for (; i <= last; ++i) {
            if (json[i] == '"' && (i == 0 || json[i - 1] != '\\')) quoted = !quoted;
            if (json[i] == ']' && !quoted) break;
        }
        if (i > last) {
            error = "unterminated_kline_row";
            candles.clear();
            return false;
        }
        Candle candle;
        if (!parseRow(json.substr(rowStart, i - rowStart + 1), candle)) {
            error = "invalid_kline_row_fields";
            candles.clear();
            return false;
        }
        if (!candles.empty() && candle.openTimeMs <= candles.back().openTimeMs) {
            error = "kline_rows_not_strictly_ordered";
            candles.clear();
            return false;
        }
        candles.push_back(candle);
        ++i;
    }
    if (candles.empty()) {
        error = "empty_kline_array";
        return false;
    }
    error.clear();
    return true;
}
