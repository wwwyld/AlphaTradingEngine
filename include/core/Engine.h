#pragma once
#include "core/CsvMarketDataSource.h"
#include "core/EventBus.h"
#include "core/Execution.h"
#include "core/Metrics.h"
#include "core/RiskManager.h"
#include "core/RunMode.h"
#include "core/TradePermissionGate.h"
#include "account/AccountEventHandler.h"
#include "account/AccountManager.h"
#include "strategies/FundingRateStrategy.h"
#include <memory>
#include <string>
class Engine {
public:
 explicit Engine(std::string profile="default", RunMode runMode=RunMode::PAPER,
                 std::unique_ptr<IMarketDataSource> marketDataSource=nullptr);
 void run();
 EngineMetrics metrics() const { return engineMetrics; }
 EventBus eventBus;
private:
 std::string profile;
 RunMode runMode;
 TradePermissionGate permissionGate;
 FundingRateStrategy strategy;
 RiskManager riskManager;
 Execution execution;
 std::unique_ptr<IMarketDataSource> marketDataSource;
 EngineMetrics engineMetrics;
 account::AccountManager accountManager;
 account::AccountEventHandler accountEventHandler;
};
