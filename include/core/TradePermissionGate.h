#pragma once
#include "core/RunMode.h"
#include <string>

class TradePermissionGate {
public:
    explicit TradePermissionGate(RunMode mode) : mode(mode) {}

    bool allowWrite() const { return mode == RunMode::LIVE_TRADE && liveTradingSupported(); }

    std::string denyReason() const {
        return "trade_write_blocked|mode=" + runModeToString(mode);
    }

private:
    RunMode mode;
};
