#pragma once
#include "strategies/FundingRateStrategy.h"
#include <string>
class StrategyConfigLoader {
public:
 static FundingRateStrategyConfig loadFromProfile(const std::string& profile,
     const FundingRateStrategyConfig& defaults=FundingRateStrategyConfig{},
     const std::string& configRoot="config");
};
