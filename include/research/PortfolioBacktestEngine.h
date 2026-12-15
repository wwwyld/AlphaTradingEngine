#pragma once

namespace research {

enum class TradeSide {
    Flat,
    Long,
    Short
};

struct BacktestSignal {
    TradeSide side = TradeSide::Flat;
    double stopPrice = 0.0;
    double targetPrice = 0.0;
    bool valid = false;
    double riskMultiplier = 1.0;
};

} // namespace research
