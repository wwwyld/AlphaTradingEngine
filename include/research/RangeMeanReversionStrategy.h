#pragma once

#include "market/Candle.h"
#include "research/PortfolioBacktestEngine.h"

#include <cstddef>
#include <vector>

namespace research {

struct RangeMeanReversionConfig {
    std::size_t bandPeriod = 20;
    double bandDeviation = 2.0;
    std::size_t rsiPeriod = 14;
    double longRsiMax = 45.0;
    double shortRsiMin = 55.0;
    std::size_t atrPeriod = 14;
    std::size_t stopLookback = 8;
    double atrStopBuffer = 0.25;
    double minimumRewardRisk = 2.5;
    // Research ablation: require the signal candle body to confirm reversal direction.
    bool requireDirectionalCandleConfirmation = false;
};

class RangeMeanReversionStrategy {
public:
    explicit RangeMeanReversionStrategy(RangeMeanReversionConfig config = {});
    std::vector<BacktestSignal> generate(const market::KlineSeries& execution15m,
                                         const market::KlineSeries& context1h,
                                         const market::KlineSeries& context4h) const;
private:
    RangeMeanReversionConfig config_;
};

} // namespace research
