#pragma once
#include <string>

enum class SignalAction {
    HOLD,
    BUY,
    SELL
};

struct Signal {
    std::string symbol;
    SignalAction action = SignalAction::HOLD;
    double confidence = 0.0;
    double qty = 0.0;
    std::string reason;
    // Required for any order that increases absolute exposure.
    double entryPrice = 0.0;
    double stopPrice = 0.0;
    double takeProfit = 0.0;
};
