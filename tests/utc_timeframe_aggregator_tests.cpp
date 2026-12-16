#include "market/UtcTimeframeAggregator.h"

#include <cassert>
#include <cstdint>
#include <iostream>

using namespace market;
static constexpr std::int64_t minute = 60'000;
static constexpr std::int64_t day = 86'400'000;

static KlineSeries minutes(std::int64_t start, int count) {
    KlineSeries s; s.symbol = "BTCUSDT"; s.interval = "1m";
    for (int i = 0; i < count; ++i) {
        Candle c; c.openTimeMs = start + i * minute; c.closeTimeMs = c.openTimeMs + minute - 1;
        c.open = 100 + i; c.high = c.open + 2; c.low = c.open - 2;
        c.close = c.open + 1; c.volume = 1;
        s.candles.push_back(c);
    }
    return s;
}

int main() {
    // 2024-02-29 00:00 UTC: leap-day bucket is a complete 1d candle.
    const std::int64_t leapDay = 1'709'164'800'000LL;
    auto dailyInput = minutes(leapDay, 1440);
    auto daily = UtcTimeframeAggregator::aggregate(dailyInput, UtcCalendarInterval::Day);
    assert(daily.ok && daily.series.candles.size() == 1);
    const auto& d = daily.series.candles.front();
    assert(d.openTimeMs == leapDay && d.closeTimeMs == leapDay + day - 1);
    assert(d.open == 100 && d.close == 1540 && d.high == 1543 && d.low == 98);
    assert(d.volume == 1440);

    // 2024 Q1 begins Jan 1; next quarter is Apr 1 (UTC).
    const std::int64_t jan1 = 1'704'067'200'000LL;
    assert(UtcTimeframeAggregator::bucketStart(jan1 + 90 * day,
           UtcCalendarInterval::Quarter) == jan1);
    assert(UtcTimeframeAggregator::nextBucketStart(jan1,
           UtcCalendarInterval::Quarter) == 1'711'929'600'000LL);

    // 2024-01-01 is Monday: weekly bucket starts there.
    assert(UtcTimeframeAggregator::bucketStart(jan1 + 3 * day,
           UtcCalendarInterval::Week) == jan1);

    auto incomplete = UtcTimeframeAggregator::aggregate(minutes(leapDay, 1439),
                                                         UtcCalendarInterval::Day);
    assert(incomplete.ok && incomplete.series.candles.empty());

    auto gap = minutes(leapDay, 1440);
    gap.candles.erase(gap.candles.begin() + 100);
    auto rejected = UtcTimeframeAggregator::aggregate(gap, UtcCalendarInterval::Day);
    assert(!rejected.ok);

    auto twoDays = minutes(leapDay, 2880);
    auto twoDaily = UtcTimeframeAggregator::aggregate(twoDays, UtcCalendarInterval::Day);
    assert(twoDaily.ok && twoDaily.series.candles.size() == 2);
    const auto* beforeClose = UtcTimeframeAggregator::latestClosedBefore(
        twoDaily.series, leapDay + day - 1);
    assert(beforeClose == nullptr);
    const auto* afterClose = UtcTimeframeAggregator::latestClosedBefore(
        twoDaily.series, leapDay + day);
    assert(afterClose && afterClose->openTimeMs == leapDay);

    std::cout << "UTC timeframe aggregation tests passed\n";
}
