#include "core/BinanceMarkPriceSource.h"
#include "utils/HttpClient.h"
#include "utils/SimpleJson.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <thread>
#include <utility>

namespace {
bool parseFiniteDouble(const std::string& text, double& value) {
    if (text.empty()) return false;
    char* end = nullptr;
    value = std::strtod(text.c_str(), &end);
    return end != text.c_str() && end != nullptr && *end == '\0' && std::isfinite(value);
}
}

BinanceMarkPriceSource::BinanceMarkPriceSource(
    std::string symbol, std::chrono::milliseconds pollInterval)
    : symbol_(std::move(symbol)), pollInterval_(pollInterval) {}

bool BinanceMarkPriceSource::start() {
    error_.clear();
    if (symbol_ != "BTCUSDT") {
        error_ = "unsupported_symbol:only_BTCUSDT_is_enabled";
        return false;
    }
    if (pollInterval_.count() < 250 || pollInterval_.count() > 60000) {
        error_ = "invalid_poll_interval_ms:expected_250_to_60000";
        return false;
    }
    started_ = true;
    firstPoll_ = true;
    return true;
}

std::optional<MarketData> BinanceMarkPriceSource::next() {
    if (!started_) {
        error_ = "market_data_source_not_started";
        return std::nullopt;
    }
    if (!firstPoll_) {
        std::this_thread::sleep_until(lastPoll_ + pollInterval_);
    }
    firstPoll_ = false;
    lastPoll_ = std::chrono::steady_clock::now();

    const std::string url =
        "https://fapi.binance.com/fapi/v1/premiumIndex?symbol=" + symbol_;
    const auto response = HttpClient::get(url);
    MarketData tick;
    if (!parseResponse(response, symbol_, tick, error_)) {
        started_ = false;
        return std::nullopt;
    }

    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    if (!isFreshTimestamp(tick.timestamp, now)) {
        error_ = "stale_or_future_market_data_timestamp";
        started_ = false;
        return std::nullopt;
    }
    return tick;
}

std::string BinanceMarkPriceSource::lastError() const {
    return error_;
}

bool BinanceMarkPriceSource::isFreshTimestamp(const std::string& timestamp,
                                              std::int64_t nowEpochSeconds,
                                              std::int64_t maxAgeSeconds) {
    if (nowEpochSeconds <= 0 || maxAgeSeconds < 0 || timestamp.empty()) {
        return false;
    }
    try {
        std::size_t parsed = 0;
        const auto eventTime = std::stoll(timestamp, &parsed);
        return parsed == timestamp.size() && eventTime > 0 &&
               eventTime >= nowEpochSeconds - maxAgeSeconds &&
               eventTime <= nowEpochSeconds + 2;
    } catch (const std::exception&) {
        return false;
    }
}

bool BinanceMarkPriceSource::parseResponse(const std::string& json,
                                           const std::string& expectedSymbol,
                                           MarketData& output,
                                           std::string& error) {
    const auto symbol = SimpleJson::extractString(json, "symbol");
    const auto markPrice = SimpleJson::extractString(json, "markPrice");
    const auto fundingRate = SimpleJson::extractString(json, "lastFundingRate");
    const auto eventTime = SimpleJson::extractInt64(json, "time");
    const auto nextFundingTime = SimpleJson::extractInt64(json, "nextFundingTime");

    if (!symbol || !markPrice || !fundingRate || !eventTime || !nextFundingTime) {
        error = "binance_mark_price_response_missing_required_fields";
        return false;
    }
    if (*symbol != expectedSymbol) {
        error = "binance_mark_price_symbol_mismatch";
        return false;
    }

    double parsedPrice = 0.0;
    double parsedFunding = 0.0;
    if (!parseFiniteDouble(*markPrice, parsedPrice) || parsedPrice <= 0.0 ||
        !parseFiniteDouble(*fundingRate, parsedFunding) || *eventTime <= 0 || *nextFundingTime <= 0) {
        error = "binance_mark_price_response_contains_invalid_values";
        return false;
    }

    output.symbol = *symbol;
    output.markPrice = parsedPrice;
    output.fundingRate = parsedFunding;
    output.timestamp = std::to_string(*eventTime / 1000);
    output.nextFundingTimeMs = *nextFundingTime;
    error.clear();
    return true;
}
