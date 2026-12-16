#include "market/TimeframeFeatureSnapshot.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

using namespace market;

static TimeframeFeatureSnapshot ready(std::int64_t open, std::int64_t close,
                                      TrendDirection direction) {
    TimeframeFeatureSnapshot s;
    s.symbol = "BTCUSDT";
    s.timeframe = "1d";
    s.barOpenTimeMs = open;
    s.barCloseTimeMs = close;
    s.direction = direction;
    s.status = FeatureStatus::Ready;
    s.strength = 0.75;
    s.volatility = 0.025;
    return s;
}

int main() {
    TimeframeSnapshotSeries series;
    std::vector<TimeframeFeatureSnapshot> items{
        ready(0, 59'999, TrendDirection::Bullish),
        ready(60'000, 119'999, TrendDirection::Bearish)
    };
    assert(series.assign(items));

    auto atClose = series.latestClosedBefore(59'999);
    assert(!atClose.found && atClose.snapshot == nullptr);

    auto exactNextOpen = series.latestClosedBefore(60'000);
    assert(exactNextOpen.found);
    assert(exactNextOpen.snapshot->barOpenTimeMs == 0);

    auto afterSecondClose = series.latestClosedBefore(120'000);
    assert(afterSecondClose.found);
    assert(afterSecondClose.snapshot->direction == TrendDirection::Bearish);

    auto missing = ready(120'000, 179'999, TrendDirection::Unavailable);
    missing.status = FeatureStatus::Unavailable;
    missing.reason = "higher timeframe history not available";
    assert(missing.isValid());

    auto neutral = ready(180'000, 239'999, TrendDirection::Unavailable);
    neutral.status = FeatureStatus::Ready;
    neutral.direction = TrendDirection::Neutral;
    assert(neutral.isValid());

    auto invalid = ready(240'000, 299'999, TrendDirection::Bullish);
    invalid.strength = std::numeric_limits<double>::quiet_NaN();
    assert(!invalid.isValid());

    auto invalidReady = ready(300'000, 359'999, TrendDirection::Unavailable);
    assert(!invalidReady.isValid());

    assert(!series.assign({items[1], items[0]}));
    auto mixed = items;
    mixed[1].timeframe = "4h";
    assert(!series.assign(mixed));

    TimeframeSnapshotSeries empty;
    assert(empty.assign({}));
    assert(!empty.latestClosedBefore(1).found);

    std::cout << "Timeframe feature snapshot tests passed\n";
}
