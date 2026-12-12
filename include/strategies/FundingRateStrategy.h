#pragma once
#include "core/Strategy.h"
class FundingRateStrategy : public Strategy {
public:
 explicit FundingRateStrategy(double triggerRate=0.0005, double defaultQty=0.001, double momentumFilter=0.003);
 std::optional<Signal> onMarketData(const MarketData& tick) override;
private:
 double triggerRate;
 double defaultQty;
 double momentumFilter;
 double lastPrice;
};
