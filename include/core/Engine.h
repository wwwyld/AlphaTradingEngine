#pragma once
#include "core/EventBus.h"
#include "core/Execution.h"
#include "core/RiskManager.h"
#include "exchange/BinanceUserStream.h"
#include "exchange/FuturesAPI.h"
#include "strategies/FundingRateStrategy.h"

class Engine {
public:
    Engine();

    void run();

    EventBus eventBus;

private:
    FundingRateStrategy strategy;
    RiskManager riskManager;
    Execution execution;
    FuturesAPI futuresApi;
    BinanceUserStream userStream;
};
