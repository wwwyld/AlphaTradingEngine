#pragma once
#include <cstdint>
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
    std::int64_t signalCandleOpenTimeMs = 0;
};
