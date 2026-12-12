#pragma once
#include "core/CsvMarketDataSource.h"
#include "core/CircuitBreaker.h"
#include "core/EventStore.h"
#include "core/EventBus.h"
#include "core/Execution.h"
#include "core/IExecutionGateway.h"
#include "core/IRiskManager.h"
#include "core/Metrics.h"
#include "core/EngineStatusSnapshot.h"
#include "core/RunMode.h"
#include "account/AccountEventHandler.h"
#include "account/AccountManager.h"
#include "core/Strategy.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
class Engine {
public:
 explicit Engine(std::string profile="default",RunMode runMode=RunMode::PAPER,
                 std::unique_ptr<IMarketDataSource> marketDataSource=nullptr,
                 std::unique_ptr<IExecutionGateway> executionGateway=nullptr,
                 std::unique_ptr<Strategy> strategy=nullptr,
                 std::unique_ptr<IRiskManager> riskManager=nullptr);
 void run();
 EngineMetrics metrics() const;
 EngineStatusSnapshot status() const;
 EventBus eventBus;
private:
 void writePostMortemReport() const;
 void publishStatus(EngineStatusSnapshot snapshot);
 std::string profile;
 RunMode runMode;
 std::unique_ptr<Strategy> strategy;
 std::unique_ptr<IRiskManager> riskManager;
 Execution execution;
 std::unique_ptr<IMarketDataSource> marketDataSource;
 std::unique_ptr<IExecutionGateway> executionGateway;
 EngineMetrics engineMetrics;
 CircuitBreaker circuitBreaker;
 FileEventStore eventStore;
 account::AccountManager accountManager;
 account::AccountEventHandler accountEventHandler;
 std::shared_ptr<const EngineStatusSnapshot> statusSnapshot_;
};
