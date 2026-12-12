#pragma once
#include "core/Strategy.h"
struct FundingRateStrategyConfig {
 double triggerRate=0.0005;
 double defaultQty=0.001;
 double momentumFilter=0.003;
};
class FundingRateStrategy : public Strategy {
public:
 explicit FundingRateStrategy(double triggerRate=0.0005,double defaultQty=0.001,double momentumFilter=0.003);
 explicit FundingRateStrategy(const FundingRateStrategyConfig& config);
 std::optional<Signal> onMarketData(const MarketData& tick) override;
 std::string strategyId() const override { return "FundingRateStrategy"; }
 std::string strategyVersion() const override { return "1.0.0"; }
private:
 double triggerRate;
 double defaultQty;
 double momentumFilter;
 double lastPrice;
};
