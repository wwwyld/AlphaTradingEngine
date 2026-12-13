#pragma once
#include "core/IRiskManager.h"
#include <cstdint>
#include <deque>
#include <string>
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
 explicit RiskManager(RiskConfig config={}, std::string stateFilePath={});
 RiskDecision evaluate(const Signal& signal,double currentPrice,double currentPositionQty,std::int64_t nowEpochSec) override;
 RiskDecision evaluateSized(const Signal& signal,double currentPrice,double currentPositionQty,
                             double equity,std::int64_t nowEpochSec) override;
 void recordTradePnl(double realizedPnl) override;
 void recordCashflowPnl(double cashflowPnl) override;
 void beginDailyReplay(std::int64_t nowEpochSec) override;
 void resetDaily() override;
 bool isHalted() const override;
 double dailyPnlSnapshot() const { return dailyPnl; }
 int consecutiveLossesSnapshot() const { return consecutiveLosses; }
private:
 void pruneOrderWindow(std::int64_t nowEpochSec);
 void rollDailyWindow(std::int64_t nowEpochSec);
 void loadState();
 void saveState() const;
 RiskConfig config;
 std::deque<std::int64_t> orderTimes;
 int consecutiveLosses;
 double dailyPnl;
 bool halted;
 std::string stateFilePath;
 std::int64_t currentDayKey = -1;
};
