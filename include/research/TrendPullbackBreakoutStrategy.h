#pragma once
#include "research/PortfolioBacktestEngine.h"
#include "market/Candle.h"
#include <cstddef>
#include <vector>
namespace research {
struct TrendPullbackBreakoutConfig {
    std::size_t trendFastEma = 20, trendSlowEma = 50, pullbackEma = 20, atrPeriod = 14;
    std::size_t pullbackLookback = 8, breakoutLookback = 20;
    double atrStopMultiplier = 1.5, rewardRisk = 2.0, minAtrPercent = 0.001;
};
class TrendPullbackBreakoutStrategy {
public:
    explicit TrendPullbackBreakoutStrategy(TrendPullbackBreakoutConfig config = {});
    std::vector<BacktestSignal> generate(const market::KlineSeries& execution15m,
                                         const market::KlineSeries& trend1h,
                                         const market::KlineSeries& trend4h) const;
private:
    TrendPullbackBreakoutConfig config_;
};
}
