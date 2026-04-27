#pragma once
#include "core/Signal.h"
#include <cstdint>
#include <deque>
#include <string>

struct RiskDecision {
    bool approved = false;
    std::string reason;
};

struct RiskConfig {
    double maxAbsPositionQty = 0.01;
    double maxOrderNotional = 1000.0;
    int maxOrdersPerMinute = 10;
    int maxConsecutiveLosses = 3;
    double maxDailyLoss = 200.0;
};

class RiskManager {
public:
    explicit RiskManager(RiskConfig config = {});

    RiskDecision evaluate(const Signal& signal,
                          double currentPrice,
                          double currentPositionQty,
                          std::int64_t nowEpochSec);

    void recordTradePnl(double realizedPnl);
    void resetDaily();
    bool isHalted() const;

private:
    void pruneOrderWindow(std::int64_t nowEpochSec);

    RiskConfig config;
    std::deque<std::int64_t> orderTimes;
    int consecutiveLosses;
    double dailyPnl;
    bool halted;
};
