#include "core/Engine.h"
#include "core/EngineStatusSnapshot.h"
#include "core/Event.h"
#include "core/ErrorModel.h"
#include "core/PaperExecutionGateway.h"
#include "core/RiskConfigLoader.h"
#include "strategies/FundingRateStrategy.h"
#include "strategies/StrategyConfigLoader.h"
#include "research/PostMortem.h"
#include <chrono>
#include <ctime>
#include <iomanip>
#include <memory>
#include <sstream>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <utility>
namespace {
std::string envOr(const char* key,const std::string& fallback) {
 const char* value=std::getenv(key); return value && *value ? value : fallback;
}
std::string configRoot() { return envOr("ALPHA_CONFIG_DIR","config"); }
std::string marketDataPath() {
 return envOr("ALPHA_MARKET_DATA_FILE",(std::filesystem::path(configRoot())/"market_data.csv").string());
}
std::string executionStatePath() { return envOr("ALPHA_EXECUTION_STATE_FILE","runtime/execution_state.csv"); }
std::string circuitBreakerStatePath() { return envOr("ALPHA_CIRCUIT_BREAKER_STATE_FILE","runtime/circuit_breaker.log"); }
std::string eventStorePath() { return envOr("ALPHA_EVENT_STORE_FILE","runtime/events.journal"); }
std::string postMortemReportPath() { return envOr("ALPHA_POST_MORTEM_REPORT_FILE","runtime/post_mortem/latest.txt"); }
std::int64_t epochSeconds(const std::string& value) {
 try { std::size_t n=0; auto t=std::stoll(value,&n); return n==value.size()?t:0; }
 catch(const std::exception&) { return 0; }
}
std::string utcNow() {
 const auto now = std::chrono::system_clock::now();
 const std::time_t value = std::chrono::system_clock::to_time_t(now);
 std::tm tm{};
#if defined(_WIN32)
 gmtime_s(&tm, &value);
#else
 gmtime_r(&value, &tm);
#endif
 std::ostringstream out;
 out << std::put_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
 return out.str();
}
class ScopeExit {
public:
 explicit ScopeExit(std::function<void()> action) : action_(std::move(action)) {}
 ~ScopeExit() noexcept {
  try { if(action_) action_(); }
  catch(const std::exception& error) { std::cerr << "post-mortem report failed: " << error.what() << "\n"; }
  catch(...) { std::cerr << "post-mortem report failed: unknown error\\n"; }
 }
 ScopeExit(const ScopeExit&)=delete;
 ScopeExit& operator=(const ScopeExit&)=delete;
private:
 std::function<void()> action_;
};
void decorateEvent(Event& event,const std::string& source,const std::string& correlationId,const Strategy* strategy=nullptr) {
 if(event.eventId.empty()) event.eventId=makeEventId();
 event.correlationId=correlationId.empty()?event.eventId:correlationId;
 event.source=source;
 if(strategy) { event.strategyId=strategy->strategyId(); event.strategyVersion=strategy->strategyVersion(); }
}
std::string actionName(SignalAction a) {
 switch(a) { case SignalAction::BUY:return "BUY"; case SignalAction::SELL:return "SELL"; case SignalAction::HOLD:return "HOLD"; }
 return "HOLD";
}
}
Engine::Engine(std::string profile,RunMode runMode,std::unique_ptr<IMarketDataSource> source,
 std::unique_ptr<IExecutionGateway> gateway,std::unique_ptr<Strategy> strategyImpl,
 std::unique_ptr<IRiskManager> riskImpl)
 : profile(std::move(profile)),runMode(runMode),
   strategy(strategyImpl?std::move(strategyImpl):std::make_unique<FundingRateStrategy>(
       StrategyConfigLoader::loadFromProfile(this->profile,FundingRateStrategyConfig{},configRoot()))),
   riskManager(riskImpl?std::move(riskImpl):std::make_unique<RiskManager>(
       RiskConfigLoader::loadFromProfile(this->profile,RiskConfig{},configRoot()))),
   execution(executionStatePath()),
   marketDataSource(source?std::move(source):std::make_unique<CsvMarketDataSource>(marketDataPath())),
   executionGateway(gateway?std::move(gateway):std::make_unique<PaperExecutionGateway>(execution)),
   circuitBreaker(circuitBreakerStatePath()),eventStore(eventStorePath()),
   accountManager(0.0),accountEventHandler(eventBus,accountManager) {
 eventBus.setEventStore(&eventStore);
 EngineStatusSnapshot initial;
 initial.mode = runMode;
 initial.marketDataSource = marketDataSource ? marketDataSource->sourceName() : "UNKNOWN";
 initial.executionGateway = executionGateway ? executionGateway->name() : "UNKNOWN";
 initial.riskHalted = circuitBreaker.isHalted();
 publishStatus(std::move(initial));
}
void Engine::publishStatus(EngineStatusSnapshot snapshot) {
 snapshot.observedAt = utcNow();
 std::shared_ptr<const EngineStatusSnapshot> immutable =
     std::make_shared<const EngineStatusSnapshot>(std::move(snapshot));
 std::atomic_store_explicit(&statusSnapshot_, std::move(immutable), std::memory_order_release);
}
EngineStatusSnapshot Engine::status() const {
 const auto snapshot = std::atomic_load_explicit(&statusSnapshot_, std::memory_order_acquire);
 return snapshot ? *snapshot : EngineStatusSnapshot{};
}
EngineMetrics Engine::metrics() const {
 const auto snapshot = status();
 EngineMetrics result;
 result.ordersSubmitted = static_cast<int>(snapshot.ordersSubmitted);
 result.ordersDenied = static_cast<int>(snapshot.ordersDenied);
 result.riskRejections = static_cast<int>(snapshot.riskRejections);
 result.totalSubmitLatencyMs = snapshot.averageSubmitLatencyMs *
     static_cast<double>(snapshot.ordersSubmitted);
 return result;
}
void Engine::writePostMortemReport() const {
 const auto report=research::PostMortemEngine{}.analyze(eventStore.readAll());
 const std::filesystem::path path(postMortemReportPath());
 if(path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
 std::ofstream output(path,std::ios::trunc);
 if(!output) throw std::runtime_error("cannot create post-mortem report");
 output << report.toText();
 output.flush();
 if(!output) throw std::runtime_error("cannot persist post-mortem report");
}
void Engine::run() {
 auto starting = status();
 starting.lifecycle = EngineLifecycle::STARTING;
 starting.lastError.clear();
 publishStatus(starting);
 ScopeExit postMortemOnExit([this] { writePostMortemReport(); });
 ScopeExit statusOnExit([this] {
  auto snapshot = status();
  snapshot.lifecycle = EngineLifecycle::STOPPED;
  snapshot.marketDataConnected = false;
  snapshot.riskHalted = circuitBreaker.isHalted() || riskManager->isHalted();
  snapshot.ordersSubmitted = static_cast<std::uint64_t>(engineMetrics.ordersSubmitted);
  snapshot.ordersDenied = static_cast<std::uint64_t>(engineMetrics.ordersDenied);
  snapshot.riskRejections = static_cast<std::uint64_t>(engineMetrics.riskRejections);
  snapshot.averageSubmitLatencyMs = engineMetrics.avgSubmitLatencyMs();
  publishStatus(std::move(snapshot));
 });
 if(circuitBreaker.isHalted()) {
  auto snapshot = status();
  snapshot.riskHalted = true;
  publishStatus(snapshot);
  const auto state=circuitBreaker.snapshot();
  ErrorModel err{"risk","PERSISTED_CIRCUIT_BREAKER",state.reason,state.incidentId,false};
  eventBus.publish({EventType::RISK,"ENGINE",err.toAction(),0.0,0.0,""});
  return;
 }
 if(runMode==RunMode::LIVE_TRADE) {
  ErrorModel err{"engine","LIVE_TRADING_DISABLED",
   "live trading is disabled: production market-data and execution adapters are not ready","startup",false};
  eventBus.publish({EventType::RISK,"ENGINE",err.toAction(),0.0,0.0,""});
   return;
 }
 if(!executionGateway || executionGateway->isLive()) {
  ErrorModel err{"execution","UNSAFE_GATEWAY_FOR_MODE",
   "PAPER/observe modes reject live execution gateways","startup",false};
  eventBus.publish({EventType::RISK,"ENGINE",err.toAction(),0.0,0.0,""}); return;
 }
 if(!marketDataSource || !marketDataSource->start()) {
  const std::string why=marketDataSource?marketDataSource->lastError():"market_data_source_not_configured";
  auto snapshot = status();
  snapshot.lastError = why;
  snapshot.marketDataConnected = false;
  publishStatus(snapshot);
  ErrorModel err{"market_data","SOURCE_START_FAILED",why,"startup",false};
  eventBus.publish({EventType::RISK,"ENGINE",err.toAction(),0.0,0.0,""}); return;
 }
 auto running = status();
 running.lifecycle = EngineLifecycle::RUNNING;
 running.marketDataConnected = true;
 running.lastError.clear();
 publishStatus(running);
 while(auto tick=marketDataSource->next()) {
  auto liveSnapshot = status();
  liveSnapshot.lifecycle = EngineLifecycle::RUNNING;
  liveSnapshot.marketDataConnected = true;
  liveSnapshot.riskHalted = circuitBreaker.isHalted() || riskManager->isHalted();
  liveSnapshot.ordersSubmitted = static_cast<std::uint64_t>(engineMetrics.ordersSubmitted);
  liveSnapshot.ordersDenied = static_cast<std::uint64_t>(engineMetrics.ordersDenied);
  liveSnapshot.riskRejections = static_cast<std::uint64_t>(engineMetrics.riskRejections);
  liveSnapshot.averageSubmitLatencyMs = engineMetrics.avgSubmitLatencyMs();
  publishStatus(std::move(liveSnapshot));
  const auto now=epochSeconds(tick->timestamp);
  if(now<=0) {
   ErrorModel err{"market_data","INVALID_TIMESTAMP","timestamp must be Unix epoch seconds","market-data",false};
   eventBus.publish({EventType::RISK,tick->symbol,err.toAction(),tick->markPrice,0.0,tick->timestamp});
  return;
  }
  Event marketEvent{EventType::MARKET,tick->symbol,"TICK",tick->markPrice,0.0,tick->timestamp};
  decorateEvent(marketEvent,"market_data","");
  eventBus.publish(marketEvent);
  auto signalOpt=strategy->onMarketData(*tick); if(!signalOpt) continue;
  const auto& signal=*signalOpt;
  Event signalEvent{EventType::SIGNAL,signal.symbol,actionName(signal.action),tick->markPrice,signal.qty,tick->timestamp};
  decorateEvent(signalEvent,"strategy",makeEventId(),strategy.get());
  eventBus.publish(signalEvent);
  const auto decision=riskManager->evaluate(signal,tick->markPrice,executionGateway->positionQty(),now);
  if(!decision.approved) {
   ++engineMetrics.riskRejections;
   ErrorModel err{"risk","RISK_REJECT",decision.reason,"market-data",false};
   Event riskEvent{EventType::RISK,signal.symbol,err.toAction(),tick->markPrice,signal.qty,tick->timestamp};
   decorateEvent(riskEvent,"risk",signalEvent.correlationId,strategy.get());
   eventBus.publish(riskEvent);
   if(riskManager->isHalted()) {
    const auto incidentId=makeEventId();
    circuitBreaker.halt(incidentId,decision.reason);
    break;
   }
   continue;
  }
  if(runMode!=RunMode::PAPER) {
   ++engineMetrics.ordersDenied;
   ErrorModel err{"execution","OBSERVE_ONLY","run mode does not permit order submission","market-data",false};
   Event riskEvent{EventType::RISK,signal.symbol,err.toAction(),tick->markPrice,signal.qty,tick->timestamp};
   decorateEvent(riskEvent,"risk",signalEvent.correlationId,strategy.get());
   eventBus.publish(riskEvent); continue;
  }
  const auto start=std::chrono::steady_clock::now();
  auto order=executionGateway->submit(signal,tick->timestamp,"paper");
  const auto finish=std::chrono::steady_clock::now();
  ++engineMetrics.ordersSubmitted;
  engineMetrics.totalSubmitLatencyMs+=std::chrono::duration<double,std::milli>(finish-start).count();
  decorateEvent(order.orderEvent,"execution",signalEvent.correlationId,strategy.get());
  eventBus.publish(order.orderEvent);
  auto fill=executionGateway->fill(order.orderId,signal.qty,tick->markPrice,tick->timestamp);
  decorateEvent(fill.orderEvent,"execution",signalEvent.correlationId,strategy.get());
  decorateEvent(fill.tradeEvent,"execution",signalEvent.correlationId,strategy.get());
  eventBus.publish(fill.orderEvent); eventBus.publish(fill.tradeEvent);
  riskManager->recordTradePnl(fill.realizedPnl);
  if(riskManager->isHalted()) {
   const auto incidentId=makeEventId();
   circuitBreaker.halt(incidentId,"risk_manager_halted_after_trade");
   ErrorModel err{"risk","CIRCUIT_BREAKER","risk manager halted; persistent circuit breaker latched",incidentId,false};
   Event riskEvent{EventType::RISK,tick->symbol,err.toAction(),tick->markPrice,0.0,tick->timestamp};
   decorateEvent(riskEvent,"risk",signalEvent.correlationId,strategy.get());
   eventBus.publish(riskEvent); break;
  }
 }
 const auto sourceError=marketDataSource->lastError();
 if(!sourceError.empty()) {
  auto snapshot = status();
  snapshot.lastError = sourceError;
  snapshot.marketDataConnected = false;
  publishStatus(snapshot);
  ErrorModel err{"market_data","SOURCE_READ_FAILED",sourceError,"market-data",false};
  eventBus.publish({EventType::RISK,"ENGINE",err.toAction(),0.0,0.0,""});
 }
 eventBus.publish({EventType::RISK,"ENGINE",
  "metrics|orders_submitted="+std::to_string(engineMetrics.ordersSubmitted)+
  "|orders_denied="+std::to_string(engineMetrics.ordersDenied)+
  "|risk_rejections="+std::to_string(engineMetrics.riskRejections)+
  "|avg_submit_latency_ms="+std::to_string(engineMetrics.avgSubmitLatencyMs()),0.0,0.0,""});
}
