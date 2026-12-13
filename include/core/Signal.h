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
    double stopPrice = 0.0;
    double targetPrice = 0.0;
};
