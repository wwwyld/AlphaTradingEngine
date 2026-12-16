#pragma once
#include "research/PortfolioBacktestEngine.h"
#include "market/Candle.h"
#include <cstddef>
#include <vector>

namespace research {
enum class TrendEntryMode { Combined, PullbackOnly, BreakoutOnly, ConfirmedBreakoutPullback };
struct TrendPullbackBreakoutConfig {
    std::size_t trendFastEma = 20;
    std::size_t trendSlowEma = 50;
    std::size_t pullbackEma = 20;
    std::size_t atrPeriod = 14;
    std::size_t pullbackLookback = 8;
    std::size_t breakoutLookback = 20;
    // Maximum 15m candles allowed between confirmed breakout and retest confirmation.
    std::size_t breakoutRetestMaxWaitBars = 8;
    // Retest proximity and structural invalidation are ATR-scaled.
    double breakoutRetestToleranceAtr = 0.25;
    double atrStopMultiplier = 1.5;
    double rewardRisk = 2.5;
    double minAtrPercent = 0.001;
    TrendEntryMode entryMode = TrendEntryMode::Combined;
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
