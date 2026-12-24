#include "research/DailyCandleAggregator.h"

#include <cmath>
#include <iostream>
#include <string>

namespace {
market::KlineSeries makeMinutes(std::size_t count) {
    market::KlineSeries series;
    series.symbol = "BTCUSDT";
    series.interval = "1m";
    for (std::size_t i = 0; i < count; ++i) {
        const auto openTime = static_cast<std::int64_t>(i) *
            research::DailyCandleAggregator::MinuteMs;
        const double price = 100.0 + static_cast<double>(i) * 0.001;
        market::Candle candle;
        candle.openTimeMs = openTime;
        candle.closeTimeMs = openTime +
            research::DailyCandleAggregator::MinuteCloseOffsetMs;
        candle.open = price;
        candle.high = price + 1.0;
        candle.low = price - 1.0;
        candle.close = price + 0.25;
        candle.volume = 2.0;
        series.candles.push_back(candle);
    }
    return series;
}
}

int main() {
    market::KlineSeries daily;
    std::string error;

    // Two complete UTC days aggregate into exactly two D1 candles.
    auto full = makeMinutes(2880);
    if (!research::DailyCandleAggregator::buildUtcDaily(full, daily, &error))
        return 1;
    if (daily.interval != "1d" || daily.candles.size() != 2) return 2;
    if (daily.candles[0].openTimeMs != 0 ||
        daily.candles[0].closeTimeMs !=
            research::DailyCandleAggregator::DayMs - 1) return 3;
    if (std::abs(daily.candles[0].open - full.candles.front().open) > 1e-12 ||
        std::abs(daily.candles[0].close - full.candles[1439].close) > 1e-12 ||
        std::abs(daily.candles[0].volume - 2880.0) > 1e-12) return 4;

    // Partial edge days are omitted, never emitted as completed daily bars.
    auto partial = makeMinutes(2885);
    partial.candles.erase(partial.candles.begin(), partial.candles.begin() + 10);
    // Keep five minutes of a trailing partial UTC day.
    if (!research::DailyCandleAggregator::buildUtcDaily(partial, daily, &error))
        return 5;
    if (daily.candles.size() != 1 ||
        daily.candles.front().openTimeMs != research::DailyCandleAggregator::DayMs)
        return 6;

    // An interior missing minute invalidates the whole aggregation.
    auto gap = makeMinutes(2880);
    gap.candles.erase(gap.candles.begin() + 1500);
    if (research::DailyCandleAggregator::buildUtcDaily(gap, daily, &error))
        return 7;
    if (error != "minute_tape_has_gap_or_duplicate") return 8;

    std::cout << "daily candle aggregation tests passed\n";
    return 0;
}
