#pragma once
#include "core/Signal.h"
#include <cstdint>
#include <string>
struct RiskDecision {
 bool approved=false;
 std::string reason;
 double quantity=0.0;
};
class IRiskManager {
public:
 virtual ~IRiskManager() = default;
 virtual RiskDecision evaluate(const Signal&,double currentPrice,double currentPositionQty,std::int64_t nowEpochSec)=0;
 virtual RiskDecision evaluateSized(const Signal& signal,double currentPrice,double currentPositionQty,
                                    double equity,std::int64_t nowEpochSec) {
     auto decision = evaluate(signal,currentPrice,currentPositionQty,nowEpochSec);
     if (decision.approved) decision.quantity = signal.qty;
     (void)equity;
     return decision;
 }
 virtual void recordTradePnl(double realizedPnl)=0;
 virtual void recordCashflowPnl(double cashflowPnl) { recordTradePnl(cashflowPnl); }
 virtual void beginDailyReplay(std::int64_t nowEpochSec) { (void)nowEpochSec; }
 virtual void resetDaily()=0;
 virtual bool isHalted() const=0;
};
