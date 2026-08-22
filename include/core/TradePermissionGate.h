#pragma once
#include "core/RunMode.h"
#include <string>

class TradePermissionGate {
public:
    explicit TradePermissionGate(RunMode mode) : mode(mode) {}

    // PAPER and SHADOW allow simulated order writes.
    // LIVE_READONLY blocks all writes. LIVE_TRADE allows real exchange writes.
    bool allowWrite() const {
        return mode == RunMode::PAPER
            || mode == RunMode::SHADOW
            || mode == RunMode::LIVE_TRADE;
    }

    std::string denyReason() const {
        return "trade_write_blocked|mode=" + runModeToString(mode);
    }

private:
    RunMode mode;
};
