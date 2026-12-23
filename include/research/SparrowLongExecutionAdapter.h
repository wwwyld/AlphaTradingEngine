#pragma once

#include "market/Candle.h"
#include "research/SparrowLongStrategy.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace research {

struct SparrowLongExecutionEvent {
    SparrowLongEventType type = SparrowLongEventType::EnterLong;
    std::size_t signalBar5m = 0;
    std::size_t executionBar1m = 0;
    std::int64_t signalCloseTimeMs = 0;
    std::int64_t executionOpenTimeMs = 0;
    double signalClose = 0.0;
};

// Converts completed 1m candles to fully-formed, UTC-aligned 5m candles.
// Incomplete groups and groups containing any missing minute are discarded;
// no partial candle can generate a strategy signal.
inline bool aggregateClosedMinuteBarsToFiveMinutes(
    const market::KlineSeries& minuteBars,
    market::KlineSeries& fiveMinuteBars,
    std::string* error = nullptr) {
    const auto fail = [&](const char* message) {
        if (error) *error = message;
        fiveMinuteBars = {};
        return false;
    };
    if (!minuteBars.isValid() || minuteBars.interval != "1m")
        return fail("invalid_minute_series_for_5m_aggregation");

    market::KlineSeries result;
    result.symbol = minuteBars.symbol;
    result.interval = "5m";
    std::size_t i = 0;
    while (i + 5 <= minuteBars.candles.size()) {
        const auto bucket = minuteBars.candles[i].openTimeMs / 300000;
        const auto expectedOpen = bucket * 300000;
        bool complete = minuteBars.candles[i].openTimeMs == expectedOpen;
        for (std::size_t j = 0; complete && j < 5; ++j) {
            const auto& candle = minuteBars.candles[i + j];
            complete = candle.openTimeMs == expectedOpen +
                    static_cast<std::int64_t>(j) * 60000 &&
                candle.closeTimeMs == candle.openTimeMs + 59999;
        }
        if (!complete) {
            ++i;
            continue;
        }
        market::Candle aggregate;
        aggregate.openTimeMs = expectedOpen;
        aggregate.closeTimeMs = expectedOpen + 299999;
        aggregate.open = minuteBars.candles[i].open;
        aggregate.high = minuteBars.candles[i].high;
        aggregate.low = minuteBars.candles[i].low;
        aggregate.close = minuteBars.candles[i + 4].close;
        aggregate.volume = 0.0;
        for (std::size_t j = 0; j < 5; ++j) {
            aggregate.high = std::max(aggregate.high, minuteBars.candles[i + j].high);
            aggregate.low = std::min(aggregate.low, minuteBars.candles[i + j].low);
            aggregate.volume += minuteBars.candles[i + j].volume;
        }
        result.candles.push_back(aggregate);
        i += 5;
    }
    if (!result.isValid()) return fail("no_complete_5m_candles_after_aggregation");
    fiveMinuteBars = std::move(result);
    if (error) error->clear();
    return true;
}

// A signal becomes actionable only at the first 1m open strictly after the
// 5m candle's close timestamp. This avoids same-candle and look-ahead fills.
inline bool mapSparrowEventsToNextMinuteOpen(
    const std::vector<SparrowLongEvent>& signals,
    const market::KlineSeries& minuteBars,
    std::vector<SparrowLongExecutionEvent>& executionEvents,
    std::string* error = nullptr) {
    const auto fail = [&](const char* message) {
        if (error) *error = message;
        executionEvents.clear();
        return false;
    };
    if (!minuteBars.isValid() || minuteBars.interval != "1m")
        return fail("invalid_minute_series_for_sparrow_execution");
    std::vector<SparrowLongExecutionEvent> mapped;
    mapped.reserve(signals.size());
    for (const auto& signal : signals) {
        const auto it = std::upper_bound(minuteBars.candles.begin(),
            minuteBars.candles.end(), signal.signalCloseTimeMs,
            [](std::int64_t time, const market::Candle& candle) {
                return time < candle.openTimeMs;
            });
        if (it == minuteBars.candles.end()) continue;
        const auto index = static_cast<std::size_t>(it - minuteBars.candles.begin());
        if (it->openTimeMs <= signal.signalCloseTimeMs)
            return fail("sparrow_event_mapped_to_non_future_minute");
        mapped.push_back({signal.type, signal.signalBar, index,
            signal.signalCloseTimeMs, it->openTimeMs, signal.signalClose});
    }
    executionEvents = std::move(mapped);
    if (error) error->clear();
    return true;
}

} // namespace research
