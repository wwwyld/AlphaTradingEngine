#pragma once
#include "core/Signal.h"
#include "research/TrendPullbackBreakoutStrategy.h"
#include <vector>

namespace strategies {
class TrendStrategyAdapter {
public:
    static std::vector<Signal> generate(
        const market::KlineSeries& execution15m,
        const market::KlineSeries& trend1h,
        const market::KlineSeries& trend4h,
        research::TrendPullbackBreakoutConfig config = {});
};
}
