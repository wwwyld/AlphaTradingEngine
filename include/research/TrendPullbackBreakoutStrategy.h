#pragma once
#include "research/PortfolioBacktestEngine.h"
#include "market/Candle.h"
#include <cstddef>
#include <vector>

namespace research {
struct TrendPullbackBreakoutConfig {
    std::size_t h1FastEma = 20;
    std::size_t h1SlowEma = 50;
    std::size_t h4FastEma = 50;
    std::size_t h4SlowEma = 200;
    std::size_t pullbackEma = 20;
    std::size_t atrPeriod = 14;
    std::size_t pullbackLookback = 8;
    std::size_t breakoutLookback = 20;
    double atrStopMultiplier = 1.5;
    double rewardRisk = 2.0;
    double minAtrPercent = 0.001;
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
