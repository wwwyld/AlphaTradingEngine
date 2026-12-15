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
    // Strategy-native values captured on the signal candle (before next-open fill).
    double signalClose = 0.0;
    double strategyAtr = 0.0;
    double trendEma = 0.0;
    double h1FastEma = 0.0;
    double h1SlowEma = 0.0;
    double h4FastEma = 0.0;
    double h4SlowEma = 0.0;
    double priorHigh = 0.0;
    double priorLow = 0.0;
    double swingLow = 0.0;
    double swingHigh = 0.0;
    double breakoutDistanceAtr = 0.0;
    double rsi = 0.0;
    double bbLower = 0.0;
    double bbMiddle = 0.0;
    double bbUpper = 0.0;
    double previousLowerBand = 0.0;
    double previousUpperBand = 0.0;
    double stopDistanceAtr = 0.0;
    double targetDistanceAtr = 0.0;
    bool pullbackDetected = false;
    bool breakoutConfirmed = false;
    bool bandReentry = false;
};

} // namespace research
