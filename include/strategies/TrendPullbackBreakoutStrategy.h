#pragma once
#include "core/Strategy.h"
#include <cstdint>

class TrendPullbackBreakoutStrategy final : public Strategy {
public:
    std::optional<Signal> onMarketData(const MarketData& tick) override;
    std::string strategyId() const override { return "trend_pullback_breakout"; }
    std::string strategyVersion() const override { return "1.0.0"; }

private:
    static double ema(const std::vector<Candle>& candles, std::size_t period);
    std::int64_t lastSignalCandleOpenTimeMs_ = -1;
};
