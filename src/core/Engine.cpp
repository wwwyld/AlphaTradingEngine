#include "core/Engine.h"
#include "core/Event.h"
#include "core/ErrorModel.h"
#include "core/PaperExecutionGateway.h"
#include "core/RiskConfigLoader.h"
#include "strategies/TrendPullbackBreakoutStrategy.h"
#include "research/PostMortem.h"
#include <chrono>
#include <algorithm>
#include <cmath>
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
std::string riskStatePath() { return envOr("ALPHA_RISK_STATE_FILE","runtime/risk_state.dat"); }
std::string eventStorePath() { return envOr("ALPHA_EVENT_STORE_FILE","runtime/events.journal"); }
std::string postMortemReportPath() { return envOr("ALPHA_POST_MORTEM_REPORT_FILE","runtime/post_mortem/latest.txt"); }
std::int64_t fundingNextFromAction(const std::string& action) {
 const auto marker = action.find("next=");
 if (marker == std::string::npos) return 0;
 const auto begin = marker + 5;
 const auto end = action.find("|", begin);
 const auto token = action.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
 try { std::size_t parsed=0; const auto value=std::stoll(token,&parsed); return parsed==token.size()?value:0; }
 catch(const std::exception&) { return 0; }
}
std::int64_t signalCandleFromAction(const std::string& action) {
 const auto marker = action.find("candle_open_ms=");
 if (marker == std::string::npos) return 0;
 const auto begin = marker + 15;
 const auto end = action.find("|", begin);
 const auto token = action.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
 try { std::size_t parsed=0; const auto value=std::stoll(token,&parsed); return parsed==token.size()?value:0; }
 catch(const std::exception&) { return 0; }
}
std::int64_t epochSeconds(const std::string& value) {
 try { std::size_t n=0; auto t=std::stoll(value,&n); return n==value.size()?t:0; }
 catch(const std::exception&) { return 0; }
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
   strategy(strategyImpl?std::move(strategyImpl):std::make_unique<TrendPullbackBreakoutStrategy>()),
   riskManager(riskImpl?std::move(riskImpl):std::make_unique<RiskManager>(
       RiskConfigLoader::loadFromProfile(this->profile,RiskConfig{},configRoot()),riskStatePath())),
   execution(executionStatePath()),
   marketDataSource(source?std::move(source):std::make_unique<CsvMarketDataSource>(marketDataPath())),
   executionGateway(gateway?std::move(gateway):std::make_unique<PaperExecutionGateway>(execution,0.0004,2.0)),
   circuitBreaker(circuitBreakerStatePath()),eventStore(eventStorePath()),
   accountManager(100.0),accountEventHandler(eventBus,accountManager) {
 eventBus.setEventStore(&eventStore);
 double latestMark = 0.0;
 const auto storedEvents = eventStore.readAll();
 if (!storedEvents.empty()) {
  const auto nowEpochSec = std::chrono::duration_cast<std::chrono::seconds>(
      std::chrono::system_clock::now().time_since_epoch()).count();
  const auto utcDayStart = (nowEpochSec / 86400) * 86400;
  riskManager->beginDailyReplay(nowEpochSec);
  for (const auto& storedEvent : storedEvents) {
   const double realizedBefore = accountManager.pnl().realizedPnL;
   const double feesBefore = accountManager.pnl().feesPaid;
   if (storedEvent.type == EventType::MARKET && storedEvent.symbol == "BTCUSDT") {
    latestMark = storedEvent.price;
    accountManager.markToMarket(storedEvent.symbol, storedEvent.price);
   }
   accountEventHandler.onEvent(storedEvent);
   if (storedEvent.type == EventType::FUNDING)
    lastNextFundingTimeMs = std::max(lastNextFundingTimeMs, fundingNextFromAction(storedEvent.action));
   if (storedEvent.type == EventType::SIGNAL && storedEvent.symbol == "BTCUSDT")
    lastProcessedSignalCandleOpenTimeMs = std::max(lastProcessedSignalCandleOpenTimeMs,
                                                   signalCandleFromAction(storedEvent.action));

   const auto eventTime = epochSeconds(storedEvent.timestamp);
   if (eventTime >= utcDayStart) {
    if (storedEvent.type == EventType::TRADE) {
     const double realizedDelta = accountManager.pnl().realizedPnL - realizedBefore;
     const double feeDelta = accountManager.pnl().feesPaid - feesBefore;
     riskManager->recordTradePnl(realizedDelta - feeDelta);
    } else if (storedEvent.type == EventType::FUNDING) {
     if (storedEvent.action.rfind("PAY|", 0) == 0)
      riskManager->recordCashflowPnl(-storedEvent.fee);
     else if (storedEvent.action.rfind("RECEIVE|", 0) == 0)
      riskManager->recordCashflowPnl(storedEvent.fee);
    }
   }
  }
 }
 if (latestMark > 0.0) accountManager.markToMarket("BTCUSDT", latestMark);
 if (riskManager->isHalted() && !circuitBreaker.isHalted())
  circuitBreaker.halt(makeEventId(),"daily_risk_halt_rebuilt_from_event_journal");
 accountRecoveryConsistent = account::executionPositionMatchesLedger(
     accountManager, execution, "BTCUSDT", 1e-8) &&
     account::executionPositionHasProtectiveStop(execution, 1e-8) &&
     account::executionHasNoPendingOrders(execution);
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
void Engine::requestStop() noexcept { stopRequested.store(true, std::memory_order_relaxed); }

void Engine::run() {
 ScopeExit postMortemOnExit([this] { writePostMortemReport(); });
 if (!accountRecoveryConsistent) {
  ErrorModel err{"account","ACCOUNT_EXECUTION_STATE_MISMATCH",
   "event-journal account position does not match persisted execution position; paper trading halted","recovery",false};
  eventBus.publish({EventType::RISK,"BTCUSDT",err.toAction(),0.0,0.0,""});
  return;
 }
 if(circuitBreaker.isHalted()) {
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
  ErrorModel err{"market_data","SOURCE_START_FAILED",why,"startup",false};
  eventBus.publish({EventType::RISK,"ENGINE",err.toAction(),0.0,0.0,""}); return;
 }
 while(!stopRequested.load(std::memory_order_relaxed)) {
  auto tick=marketDataSource->next();
  if(!tick.has_value()) break;
  if(stopRequested.load(std::memory_order_relaxed)) break;
  const auto now=epochSeconds(tick->timestamp);
  if(now<=0) {
   ErrorModel err{"market_data","INVALID_TIMESTAMP","timestamp must be Unix epoch seconds","market-data",false};
   eventBus.publish({EventType::RISK,tick->symbol,err.toAction(),tick->markPrice,0.0,tick->timestamp});
  return;
  }
  Event marketEvent{EventType::MARKET,tick->symbol,"TICK",tick->markPrice,0.0,tick->timestamp};
  decorateEvent(marketEvent,"market_data","");
  eventBus.publish(marketEvent);
  accountManager.markToMarket(tick->symbol,tick->markPrice);
  if (tick->nextFundingTimeMs > 0) {
   const auto nextFunding = tick->nextFundingTimeMs;
   if (lastNextFundingTimeMs == 0) {
    Event checkpoint{EventType::FUNDING,tick->symbol,
                     "CHECKPOINT|next=" + std::to_string(nextFunding),
                     tick->markPrice,executionGateway->positionQty(),tick->timestamp};
    decorateEvent(checkpoint,"funding",makeEventId(),strategy.get());
    eventBus.publish(checkpoint);
    lastNextFundingTimeMs = nextFunding;
   } else if (nextFunding > lastNextFundingTimeMs) {
    const double fundingPosition = executionGateway->positionQty();
    const double cashAdjustment = -fundingPosition * tick->markPrice * tick->fundingRate;
    Event fundingEvent{EventType::FUNDING,tick->symbol,
       std::string(cashAdjustment < 0.0 ? "PAY|" : "RECEIVE|") +
           "paidAt=" + std::to_string(lastNextFundingTimeMs) +
           "|next=" + std::to_string(nextFunding),
       tick->markPrice,fundingPosition,tick->timestamp};
    if (std::abs(cashAdjustment) > 1e-12 && std::abs(fundingPosition) > 1e-12) {
     fundingEvent.fee = std::abs(cashAdjustment);
     decorateEvent(fundingEvent,"funding",makeEventId(),strategy.get());
     eventBus.publish(fundingEvent);
     riskManager->recordCashflowPnl(cashAdjustment);
    } else {
     fundingEvent.action = "CHECKPOINT|paidAt=" + std::to_string(lastNextFundingTimeMs) +
                           "|next=" + std::to_string(nextFunding);
     decorateEvent(fundingEvent,"funding",makeEventId(),strategy.get());
     eventBus.publish(fundingEvent);
    }
    lastNextFundingTimeMs = nextFunding;
    if (riskManager->isHalted()) {
     circuitBreaker.halt(makeEventId(),"risk_limit_breached_by_funding_payment");
     break;
    }
   } else if (nextFunding < lastNextFundingTimeMs) {
    ErrorModel err{"market_data","FUNDING_SCHEDULE_REGRESSION",
                   "exchange nextFundingTime moved backwards; paper engine halted","funding",false};
    eventBus.publish({EventType::RISK,tick->symbol,err.toAction(),tick->markPrice,0.0,tick->timestamp});
    circuitBreaker.halt(makeEventId(),"funding_schedule_regression");
    break;
   }
  }
  const double currentPosition = executionGateway->positionQty();
  if (isProtectiveStopTriggered(currentPosition, execution.activeStopPrice(), tick->markPrice)) {
   Signal exitSignal;
   exitSignal.symbol = tick->symbol;
   exitSignal.action = currentPosition > 0.0 ? SignalAction::SELL : SignalAction::BUY;
   exitSignal.qty = std::abs(currentPosition);
   exitSignal.reason = "protective_stop_triggered";
   Event stopEvent{EventType::SIGNAL,exitSignal.symbol,"STOP_EXIT",tick->markPrice,
                   exitSignal.qty,tick->timestamp};
   decorateEvent(stopEvent,"risk",makeEventId(),strategy.get());
   eventBus.publish(stopEvent);

   auto exitOrder = executionGateway->submit(exitSignal,tick->timestamp,"protective-stop");
   if (exitOrder.orderEvent.type != EventType::ORDER || exitOrder.orderId <= 0) {
    ErrorModel err{"execution","PROTECTIVE_STOP_SUBMIT_FAILED",
                   "protective stop exit order was rejected","protective-stop",false};
    eventBus.publish({EventType::RISK,tick->symbol,err.toAction(),tick->markPrice,exitSignal.qty,tick->timestamp});
    circuitBreaker.halt(makeEventId(),"protective_stop_submit_failed");
    break;
   }
   decorateEvent(exitOrder.orderEvent,"execution",stopEvent.correlationId,strategy.get());
   eventBus.publish(exitOrder.orderEvent);
   auto exitFill = executionGateway->fill(exitOrder.orderId,exitSignal.qty,tick->markPrice,tick->timestamp);
   if (exitFill.tradeEvent.type != EventType::TRADE) {
    ErrorModel err{"execution","PROTECTIVE_STOP_FILL_FAILED",
                   "protective stop exit could not be confirmed; engine halted","protective-stop",false};
    eventBus.publish({EventType::RISK,tick->symbol,err.toAction(),tick->markPrice,exitSignal.qty,tick->timestamp});
    circuitBreaker.halt(makeEventId(),"protective_stop_fill_failed");
    break;
   }
   decorateEvent(exitFill.orderEvent,"execution",stopEvent.correlationId,strategy.get());
   decorateEvent(exitFill.tradeEvent,"execution",stopEvent.correlationId,strategy.get());
   eventBus.publish(exitFill.orderEvent);
   eventBus.publish(exitFill.tradeEvent);
   riskManager->recordTradePnl(exitFill.realizedPnl - exitFill.feePaid);
   if (riskManager->isHalted()) {
    const auto incidentId = makeEventId();
    circuitBreaker.halt(incidentId,"risk_manager_halted_after_protective_stop");
    break;
   }
   continue;
  }
  auto signalOpt=strategy->onMarketData(*tick); if(!signalOpt) continue;
  auto signal=*signalOpt;
  if (signal.signalCandleOpenTimeMs > 0 &&
      signal.signalCandleOpenTimeMs <= lastProcessedSignalCandleOpenTimeMs) continue;
  const auto decision=riskManager->evaluateSized(signal,tick->markPrice,executionGateway->positionQty(),
                                                 accountManager.account().equity,now);
  if(decision.approved) signal.qty=decision.quantity;
  std::string signalAction = actionName(signal.action);
  if (signal.signalCandleOpenTimeMs > 0)
   signalAction += "|candle_open_ms=" + std::to_string(signal.signalCandleOpenTimeMs);
  Event signalEvent{EventType::SIGNAL,signal.symbol,signalAction,tick->markPrice,signal.qty,tick->timestamp};
  decorateEvent(signalEvent,"strategy",makeEventId(),strategy.get());
  eventBus.publish(signalEvent);
  if (signal.signalCandleOpenTimeMs > 0)
   lastProcessedSignalCandleOpenTimeMs = std::max(lastProcessedSignalCandleOpenTimeMs,
                                                  signal.signalCandleOpenTimeMs);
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
  riskManager->recordTradePnl(fill.realizedPnl - fill.feePaid);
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
  ErrorModel err{"market_data","SOURCE_READ_FAILED",sourceError,"market-data",false};
  eventBus.publish({EventType::RISK,"ENGINE",err.toAction(),0.0,0.0,""});
 }
 eventBus.publish({EventType::RISK,"ENGINE",
  "metrics|orders_submitted="+std::to_string(engineMetrics.ordersSubmitted)+
  "|orders_denied="+std::to_string(engineMetrics.ordersDenied)+
  "|risk_rejections="+std::to_string(engineMetrics.riskRejections)+
  "|avg_submit_latency_ms="+std::to_string(engineMetrics.avgSubmitLatencyMs()),0.0,0.0,""});
}
