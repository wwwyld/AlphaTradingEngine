#include "research/TimeframeAlignment.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {
market::KlineSeries series(const char* interval,
                           const std::vector<std::pair<std::int64_t, std::int64_t>>& times) {
    market::KlineSeries out;
    out.symbol = "BTCUSDT";
    out.interval = interval;
    for (const auto& t : times) {
        market::Candle c;
        c.openTimeMs = t.first;
        c.closeTimeMs = t.second;
        c.open = c.high = c.low = c.close = 100.0;
        c.volume = 1.0;
        out.candles.push_back(c);
    }
    return out;
}
}

int main() {
    constexpr std::int64_t day = 86'400'000;
    constexpr std::int64_t minute = 60'000;

    const auto daily = series("1d", {{0, day - 1}, {day, 2 * day - 1}});
    // UTC calendar periods are represented by their actual close timestamps.
    const auto weekly = series("1w", {{0, 7 * day - 1}, {7 * day, 14 * day - 1}});
    const auto monthly = series("1M", {{0, 31 * day - 1}, {31 * day, 60 * day - 1}});
    const auto execution = series("1m", {
        {day - minute, day - 1},
        {day, day + minute - 1},
        {2 * day, 2 * day + minute - 1}
    });

    std::vector<research::ClosedTimeframeIndices> aligned;
    std::string error;
    assert(research::buildMonthlyWeeklyDailyAlignment(
        monthly, weekly, daily, execution, aligned, &error));
    assert(aligned.size() == execution.candles.size());

    // At exactly the daily close timestamp, that daily candle is unavailable.
    assert(aligned[0].daily == research::ClosedTimeframeIndices::unavailable);
    // One minute after the daily close, the completed daily candle is available.
    assert(aligned[1].daily == 0);
    assert(aligned[2].daily == 1);

    // No future monthly/weekly candle may be selected.
    assert(aligned[0].monthly == research::ClosedTimeframeIndices::unavailable);
    assert(aligned[1].weekly == research::ClosedTimeframeIndices::unavailable);
    assert(aligned[2].weekly == research::ClosedTimeframeIndices::unavailable);

    auto unorderedCloses = daily;
    unorderedCloses.candles[1].closeTimeMs = unorderedCloses.candles[0].closeTimeMs - 1;
    assert(!research::buildMonthlyWeeklyDailyAlignment(
        monthly, weekly, unorderedCloses, execution, aligned, &error));
    assert(aligned.empty());

    auto wrong = daily;
    wrong.interval = "15m";
    assert(!research::buildMonthlyWeeklyDailyAlignment(
        monthly, weekly, wrong, execution, aligned, &error));
    assert(aligned.empty());
    assert(error == "invalid_or_mismatched_month_week_day_alignment_input");

    std::cout << "monthly_weekly_daily_alignment_tests: PASS\\n";
    return 0;
}
