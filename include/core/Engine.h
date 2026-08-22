#pragma once
#include "core/EventBus.h"
#include "core/Execution.h"
#include "core/Metrics.h"
#include "core/RiskManager.h"
#include "core/RunMode.h"
#include "core/TradePermissionGate.h"
#include "core/PaperExecution.h"
#include "exchange/BinanceUserStream.h"
#include <unordered_set>
#include "exchange/FuturesAPI.h"
#include "strategies/FundingRateStrategy.h"

class Engine {
public:
    explicit Engine(std::string profile = "default", RunMode runMode = RunMode::PAPER);

    void run();
    void stop() { running = false; }
    EngineMetrics metrics() const { return engineMetrics; }

    EventBus eventBus;

private:
    bool runLivePreflight(const std::string& timestamp);
    bool checkIdempotency(const std::string& clientOrderId);
    void publishMetrics(const std::string& timestamp);

    std::string profile;
    RunMode runMode;
    bool running = false;
    TradePermissionGate permissionGate;
    FundingRateStrategy strategy;
    RiskManager riskManager;
    Execution execution;
    PaperExecution paperExecution;
    FuturesAPI futuresApi;
    BinanceUserStream userStream;
    EngineMetrics engineMetrics;
    std::unordered_set<std::string> submittedClientOrderIds;
};
