#pragma once

namespace research {

enum class TradeSide {
    Long,
    Short
};

struct BacktestSignal {
    TradeSide side = TradeSide::Long;
    double stopLoss = 0.0;
    double takeProfit = 0.0;
    bool valid = false;
};

} // namespace research
