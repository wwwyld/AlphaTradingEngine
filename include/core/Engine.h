#pragma once
#include "core/EventBus.h"
#include "core/Execution.h"
#include "core/Metrics.h"
#include "core/RiskManager.h"
#include "core/RunMode.h"
#include "core/TradePermissionGate.h"
#include "account/AccountEventHandler.h"
#include "account/AccountManager.h"
#include "exchange/BinanceUserStream.h"
#include <unordered_set>
#include "exchange/FuturesAPI.h"
#include "strategies/FundingRateStrategy.h"

class Engine {
public:
    explicit Engine(std::string profile = "default", RunMode runMode = RunMode::PAPER);

    void run();
    EngineMetrics metrics() const { return engineMetrics; }

    EventBus eventBus;

private:
    bool runLivePreflight(const std::string& timestamp);
    void runPaperMarketData();
    bool checkIdempotency(const std::string& clientOrderId);
    std::string profile;
    RunMode runMode;
    TradePermissionGate permissionGate;
    FundingRateStrategy strategy;
    RiskManager riskManager;
    Execution execution;
    FuturesAPI futuresApi;
    BinanceUserStream userStream;
    EngineMetrics engineMetrics;
    std::unordered_set<std::string> submittedClientOrderIds;
    account::AccountManager accountManager;
    account::AccountEventHandler accountEventHandler;
};
