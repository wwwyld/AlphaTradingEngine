#pragma once
#include "core/Signal.h"
#include <cstdint>
#include <string>
struct RiskDecision {
 bool approved=false;
 std::string reason;
};
class IRiskManager {
public:
 virtual ~IRiskManager() = default;
 virtual RiskDecision evaluate(const Signal&,double currentPrice,double currentPositionQty,std::int64_t nowEpochSec)=0;
 virtual void recordTradePnl(double realizedPnl)=0;
 virtual void resetDaily()=0;
 virtual bool isHalted() const=0;
};
