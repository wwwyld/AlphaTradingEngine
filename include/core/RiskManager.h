#pragma once
#include "core/IRiskManager.h"
#include <deque>
struct RiskConfig {
 double maxAbsPositionQty=0.01;
 double maxOrderNotional=200.0;
 int maxOrdersPerMinute=3;
 int maxConsecutiveLosses=2;
 double maxDailyLoss=2.0;
 double riskPerTrade=0.01;
 double maxLeverage=1.0;
};
class RiskManager final : public IRiskManager {
public:
 explicit RiskManager(RiskConfig config={});
 RiskDecision evaluate(const Signal& signal,double currentPrice,double currentPositionQty,std::int64_t nowEpochSec) override;
 RiskDecision evaluateSized(const Signal& signal,double currentPrice,double currentPositionQty,
                             double equity,std::int64_t nowEpochSec) override;
 void recordTradePnl(double realizedPnl) override;
 void resetDaily() override;
 bool isHalted() const override;
private:
 void pruneOrderWindow(std::int64_t nowEpochSec);
 RiskConfig config;
 std::deque<std::int64_t> orderTimes;
 int consecutiveLosses;
 double dailyPnl;
 bool halted;
};
