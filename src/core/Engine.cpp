#include "core/Engine.h"
#include "core/ErrorModel.h"
#include "core/Event.h"
#include "core/RiskConfigLoader.h"
#include "execution/PaperTradingSession.h"
#include "execution/PaperAccountStateStore.h"
#include "exchange/BinanceMarketDataFeed.h"
#include "exchange/SymbolFilters.h"
#include "utils/SimpleJson.h"
#include <chrono>
#include <csignal>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <filesystem>
#include <cstdlib>
#include <thread>
#include <vector>

namespace {
volatile std::sig_atomic_t paperStopRequested = 0;
void handlePaperStopSignal(int) {
    paperStopRequested = 1;
}
}

Engine::Engine(std::string profile, RunMode runMode)
    : profile(std::move(profile)),
      runMode(runMode),
      permissionGate(this->runMode),
      strategy(0.0005, 0.001),
      riskManager(RiskConfigLoader::loadFromProfile(this->profile, RiskConfig{})),
      execution(runMode == RunMode::PAPER ? "runtime/paper_execution_state.csv" : "runtime/execution_state.csv"),
      futuresApi(std::getenv("BINANCE_API_KEY") ? std::getenv("BINANCE_API_KEY") : "",
                 std::getenv("BINANCE_API_SECRET") ? std::getenv("BINANCE_API_SECRET") : ""),
      userStream(execution,
                 ReplayGuard("runtime/replay_guard.log"),
                 [this](const std::string& key) { return futuresApi.keepAliveListenKey(key); },
                 [this]() { return futuresApi.startUserDataStream(); }),
      accountManager(10000.0),
      accountEventHandler(eventBus, accountManager) {}

bool Engine::checkIdempotency(const std::string& clientOrderId) {
    if (submittedClientOrderIds.find(clientOrderId) != submittedClientOrderIds.end()) return false;
    submittedClientOrderIds.insert(clientOrderId);
    return true;
}

bool Engine::runLivePreflight(const std::string& timestamp) {
    const std::string traceId = "preflight";
    if (std::getenv("BINANCE_API_KEY") == nullptr || std::getenv("BINANCE_API_SECRET") == nullptr) {
        ErrorModel err{"preflight", "MISSING_CREDENTIALS", "BINANCE_API_KEY or BINANCE_API_SECRET missing", traceId, false};
        eventBus.publish({EventType::RISK, "ENGINE", err.toAction(), 0.0, 0.0, timestamp});
        return false;
    }

    const auto server = futuresApi.getServerTime();
    if (!SimpleJson::hasKey(server, "serverTime")) {
        ErrorModel err{"preflight", "SERVER_TIME_FAILED", server, traceId, true};
        eventBus.publish({EventType::RISK, "ENGINE", err.toAction(), 0.0, 0.0, timestamp});
        return false;
    }

    const auto account = futuresApi.getAccountSnapshot();
    if (SimpleJson::hasKey(account, "error")) {
        ErrorModel err{"preflight", "ACCOUNT_PERMISSION_FAILED", account, traceId, false};
        eventBus.publish({EventType::RISK, "ENGINE", err.toAction(), 0.0, 0.0, timestamp});
        return false;
    }

    const auto listenKey = futuresApi.startUserDataStream();
    if (listenKey.empty()) {
        ErrorModel err{"preflight", "LISTEN_KEY_FAILED", "failed to start user data stream", traceId, true};
        eventBus.publish({EventType::RISK, "ENGINE", err.toAction(), 0.0, 0.0, timestamp});
        return false;
    }
    userStream.attachListenKey(listenKey, 1714176000);
    return true;
}


void Engine::runPaperMarketData()
{
    const std::string startupTimestamp = "paper-market-start";
    const auto filtersRaw = futuresApi.getExchangeInfoRaw();
    const auto filters = exchange::parseSymbolFilters(filtersRaw, "BTCUSDT");
    if (!filters.isValid()) {
        eventBus.publish({EventType::RISK, "BTCUSDT",
                          "PAPER_START_BLOCKED|reason=exchange_symbol_filters_unavailable",
                          0.0, 0.0, startupTimestamp});
        return;
    }

    ::execution::PaperAccountStateStore stateStore("runtime/paper_account_state.csv");
    ::execution::PaperAccountCheckpoint checkpoint;
    const bool restoring = stateStore.exists();
    std::string stateError;
    if (restoring) {
        if (!stateStore.load(checkpoint, stateError)) {
            eventBus.publish({EventType::RISK, "BTCUSDT",
                              "PAPER_START_BLOCKED|reason=checkpoint_invalid|" + stateError,
                              0.0, 0.0, startupTimestamp});
            return;
        }
        if (!execution.openOrders().empty() ||
            std::abs(execution.positionQty() - checkpoint.positionQty) > 1e-10 ||
            (std::abs(checkpoint.positionQty) > 1e-12 &&
             std::abs(execution.avgEntryPrice() - checkpoint.averagePrice) > 1e-6)) {
            eventBus.publish({EventType::RISK, "BTCUSDT",
                              "PAPER_START_BLOCKED|reason=execution_journal_checkpoint_mismatch",
                              0.0, execution.positionQty(), startupTimestamp});
            return;
        }

        account::Account restoredAccount;
        restoredAccount.cash = checkpoint.cash;
        restoredAccount.equity = checkpoint.equity;
        restoredAccount.margin = checkpoint.margin;
        restoredAccount.available = checkpoint.available;
        account::Position restoredPosition;
        restoredPosition.symbol = checkpoint.symbol;
        restoredPosition.quantity = checkpoint.positionQty;
        restoredPosition.averagePrice = checkpoint.averagePrice;
        restoredPosition.unrealizedPnL = checkpoint.unrealizedPnL;
        if (!accountManager.restoreState(restoredAccount, restoredPosition,
                checkpoint.realizedPnL, checkpoint.unrealizedPnL, checkpoint.totalFees,
                checkpoint.totalFundingCashImpact, checkpoint.lastProcessedFundingTimeMs)) {
            eventBus.publish({EventType::RISK, "BTCUSDT",
                              "PAPER_START_BLOCKED|reason=account_checkpoint_restore_rejected",
                              0.0, checkpoint.positionQty, startupTimestamp});
            return;
        }
    } else if (std::filesystem::exists("runtime/paper_execution_state.csv") ||
               std::abs(execution.positionQty()) > 1e-12 || !execution.openOrders().empty()) {
        eventBus.publish({EventType::RISK, "BTCUSDT",
                          "PAPER_START_BLOCKED|reason=execution_journal_without_account_checkpoint",
                          0.0, execution.positionQty(), startupTimestamp});
        return;
    }

    ::execution::PaperSessionConfig config;
    config.sizing.riskFraction = 0.01;
    config.sizing.maxLeverage = 1.0;
    config.strategy.rewardRisk = 2.5;
    config.sizing.quantityStep = filters.quantityStep;
    config.sizing.minQuantity = filters.minQuantity;

    ::execution::PaperTradingSession session(accountManager, execution, config);
    if (restoring) {
        const ::execution::PaperSessionCheckpointState sessionState{
            checkpoint.protectionActive, checkpoint.stopPrice, checkpoint.targetPrice,
            checkpoint.lastEntrySignalTime};
        if (!session.restoreCheckpointState(sessionState, checkpoint.positionQty)) {
            eventBus.publish({EventType::RISK, "BTCUSDT",
                              "PAPER_START_BLOCKED|reason=protective_state_restore_rejected",
                              0.0, checkpoint.positionQty, startupTimestamp});
            return;
        }
    }
    if (!restoring) {
        // Establish a valid flat-account checkpoint before the first network poll.
        // This makes an early shutdown/restart distinguishable from an untracked journal.
        ::execution::PaperAccountCheckpoint initialCheckpoint;
        if (!stateStore.save(initialCheckpoint, stateError)) {
            eventBus.publish({EventType::RISK, "BTCUSDT",
                              "PAPER_START_BLOCKED|reason=initial_checkpoint_failed|" + stateError,
                              0.0, 0.0, startupTimestamp});
            return;
        }
    }

    exchange::BinanceMarketDataFeed feed(futuresApi);
    eventBus.publish({EventType::DECISION, "BTCUSDT",
                      "PAPER_PUBLIC_MARKET_DATA_STARTED|intervals=15m,1h,4h|equity=10000USDT|risk=1%|rr=2.5|max_leverage=1x",
                      0.0, 0.0, startupTimestamp});

    paperStopRequested = 0;
    const auto previousSigInt = std::signal(SIGINT, handlePaperStopSignal);
    const auto previousSigTerm = std::signal(SIGTERM, handlePaperStopSignal);
    std::int64_t lastCheckpointMarkTimeMs = restoring ? checkpoint.lastMarkTime : 0;
    if (restoring && lastCheckpointMarkTimeMs > 0 &&
        accountManager.lastProcessedFundingTimeMs() < lastCheckpointMarkTimeMs) {
        const std::int64_t lookbackMs = 7LL * 24 * 60 * 60 * 1000;
        const std::int64_t start = std::max<std::int64_t>(
            accountManager.lastProcessedFundingTimeMs() + 1, lastCheckpointMarkTimeMs - lookbackMs);
        const auto rawHistory = futuresApi.getFundingRateHistoryRaw("BTCUSDT", start, lastCheckpointMarkTimeMs, 1000);
        const auto first = rawHistory.find_first_not_of(" \r\n\t");
        if (rawHistory.empty() || first == std::string::npos || rawHistory[first] != '[') {
            eventBus.publish({EventType::RISK, "BTCUSDT",
                              "PAPER_START_BLOCKED|reason=funding_history_gap_check_failed",
                              0.0, execution.positionQty(), startupTimestamp});
            return;
        }
        const auto missedEvents = FuturesAPI::parseFundingRateHistory(rawHistory, "BTCUSDT");
        if (!missedEvents.empty()) {
            eventBus.publish({EventType::RISK, "BTCUSDT",
                              "PAPER_START_BLOCKED|reason=unreconciled_funding_events|count=" +
                                  std::to_string(missedEvents.size()),
                              0.0, execution.positionQty(), startupTimestamp});
            return;
        }
    }

    int retryDelaySeconds = 10;
    const auto interruptibleSleep = [](int seconds) {
        for (int i = 0; i < seconds && !paperStopRequested; ++i)
            std::this_thread::sleep_for(std::chrono::seconds(1));
    };

    while (!paperStopRequested) {
        exchange::BinanceMarketSnapshot snapshot;
        std::string reason;
        if (!feed.fetchClosedSnapshot(snapshot, reason, "BTCUSDT", 500)) {
            eventBus.publish({EventType::RISK, "BTCUSDT",
                              "MARKET_DATA_REJECTED|" + reason,
                              0.0, 0.0, "server-time-unavailable"});
            interruptibleSleep(retryDelaySeconds);
            retryDelaySeconds = std::min(retryDelaySeconds * 2, 60);
            continue;
        }

        retryDelaySeconds = 10;
        const std::string timestamp = std::to_string(snapshot.serverTimeMs);
        const std::int64_t lastFundingTime = accountManager.lastProcessedFundingTimeMs();
        const std::int64_t fundingStartTime = lastFundingTime > 0
            ? lastFundingTime + 1
            : (lastCheckpointMarkTimeMs > 0 ? lastCheckpointMarkTimeMs + 1
               : std::max<std::int64_t>(1, snapshot.serverTimeMs - 7LL * 24 * 60 * 60 * 1000));
        const auto fundingHistoryRaw = futuresApi.getFundingRateHistoryRaw(
            "BTCUSDT", fundingStartTime, snapshot.serverTimeMs, 1000);
        const auto fundingFirst = fundingHistoryRaw.find_first_not_of(" \r\n\t");
        if (fundingHistoryRaw.empty() || fundingFirst == std::string::npos ||
            fundingHistoryRaw[fundingFirst] != '[') {
            eventBus.publish({EventType::RISK, "BTCUSDT",
                              "PAPER_FUNDING_HISTORY_UNAVAILABLE|new_entries_paused=true",
                              snapshot.markPrice, 0.0, timestamp});
            interruptibleSleep(10);
            continue;
        }
        const auto fundingEvents = FuturesAPI::parseFundingRateHistory(fundingHistoryRaw, "BTCUSDT");
        const auto* fundingPosition = accountManager.positions().get("BTCUSDT");
        const double fundingPositionQty = fundingPosition == nullptr ? 0.0 : fundingPosition->quantity;
        for (const auto& fundingEvent : fundingEvents) {
            if (fundingEvent.fundingTimeMs <= lastCheckpointMarkTimeMs) {
                eventBus.publish({EventType::RISK, "BTCUSDT",
                                  "PAPER_FUNDING_UNRECONCILED|funding_time=" +
                                      std::to_string(fundingEvent.fundingTimeMs),
                                  fundingEvent.markPrice, fundingPositionQty, timestamp});
                return;
            }
            const auto settlement = accountManager.settleFunding(
                fundingPositionQty, fundingEvent.markPrice, fundingEvent.fundingRate,
                fundingEvent.fundingTimeMs);
            if (!settlement.applied) {
                eventBus.publish({EventType::RISK, "BTCUSDT",
                                  "PAPER_FUNDING_SETTLEMENT_REJECTED|reason=" +
                                      std::string(settlement.reason),
                                  fundingEvent.markPrice, fundingPositionQty, timestamp});
                return;
            }
            eventBus.publish({EventType::DECISION, "BTCUSDT",
                              "PAPER_FUNDING_SETTLED|funding_time=" +
                                  std::to_string(fundingEvent.fundingTimeMs) +
                                  "|rate=" + std::to_string(fundingEvent.fundingRate) +
                                  "|cash_delta=" + std::to_string(settlement.cashDelta),
                              fundingEvent.markPrice, fundingPositionQty, timestamp});
        }
        eventBus.publish({EventType::MARKET, "BTCUSDT",
                          "BINANCE_MARK_PRICE|closed_15m=" +
                              std::to_string(snapshot.m15.candles.back().closeTimeMs) +
                              "|closed_1h=" + std::to_string(snapshot.h1.candles.back().closeTimeMs) +
                              "|closed_4h=" + std::to_string(snapshot.h4.candles.back().closeTimeMs),
                          snapshot.markPrice, 0.0, timestamp});

        const auto result = session.onMarketData(
            snapshot.m15, snapshot.h1, snapshot.h4, snapshot.markPrice, timestamp);
        // Normalize the ledger mark after a fill so checkpoint equity/PnL use
        // the exchange mark price, not the simulated slippage-adjusted fill.
        accountManager.markToMarket("BTCUSDT", snapshot.markPrice);
        if (result.acted) {
            const std::string action = result.entered ? "PAPER_ENTRY" : "PAPER_EXIT";
            const std::string orderAction = action + (result.entered
                ? "|net_rr_ex_funding=" + std::to_string(result.netRRExFunding) : "");
            eventBus.publish({EventType::ORDER, "BTCUSDT", orderAction,
                              result.fillPrice, result.quantity, timestamp});
            Event trade{EventType::TRADE, "BTCUSDT", action + "|fee=" + std::to_string(result.fee),
                        result.fillPrice, result.quantity, timestamp};
            trade.fee = result.fee;
            // PaperBroker has already applied this fill to AccountManager.
            // Keep the event for telemetry without booking the same fill twice.
            trade.accountApplied = true;
            eventBus.publish(trade);
        } else if (result.reason.find("rejected") != std::string::npos ||
                   result.reason.find("invalid") != std::string::npos ||
                   result.reason.find("unprotected") != std::string::npos ||
                   result.reason.find("protection") != std::string::npos) {
            eventBus.publish({EventType::RISK, "BTCUSDT",
                              "PAPER_DECISION_REJECTED|" + result.reason,
                              snapshot.markPrice, 0.0, timestamp});
        } else {
            eventBus.publish({EventType::DECISION, "BTCUSDT",
                              "PAPER_NO_ACTION|" + result.reason,
                              snapshot.markPrice, 0.0, timestamp});
        }

        const auto& paperAccount = accountManager.account();
        const auto& paperPnl = accountManager.pnl();
        const auto* paperPosition = accountManager.positions().get("BTCUSDT");
        const double positionQty = paperPosition == nullptr ? 0.0 : paperPosition->quantity;
        eventBus.publish({EventType::DECISION, "BTCUSDT",
                          "PAPER_ACCOUNT|equity=" + std::to_string(paperAccount.equity) +
                              "|cash=" + std::to_string(paperAccount.cash) +
                              "|margin=" + std::to_string(paperAccount.margin) +
                              "|available=" + std::to_string(paperAccount.available) +
                              "|realized_pnl=" + std::to_string(paperPnl.realizedPnL) +
                              "|unrealized_pnl=" + std::to_string(paperPnl.unrealizedPnL) +
                              "|fees=" + std::to_string(paperPnl.totalFees) +
                              "|funding_cash_impact=" + std::to_string(accountManager.totalFundingCashImpact()),
                          snapshot.markPrice, positionQty, timestamp});

        const auto sessionState = session.checkpointState();
        const auto* savedPosition = accountManager.positions().get("BTCUSDT");
        ::execution::PaperAccountCheckpoint nextCheckpoint;
        nextCheckpoint.initialEquity = checkpoint.initialEquity;
        nextCheckpoint.cash = paperAccount.cash;
        nextCheckpoint.equity = paperAccount.equity;
        nextCheckpoint.margin = paperAccount.margin;
        nextCheckpoint.available = paperAccount.available;
        nextCheckpoint.positionQty = savedPosition == nullptr ? 0.0 : savedPosition->quantity;
        nextCheckpoint.averagePrice = savedPosition == nullptr ? 0.0 : savedPosition->averagePrice;
        nextCheckpoint.realizedPnL = paperPnl.realizedPnL;
        nextCheckpoint.unrealizedPnL = paperPnl.unrealizedPnL;
        nextCheckpoint.totalFees = paperPnl.totalFees;
        nextCheckpoint.totalFundingCashImpact = accountManager.totalFundingCashImpact();
        nextCheckpoint.lastProcessedFundingTimeMs = accountManager.lastProcessedFundingTimeMs();
        nextCheckpoint.protectionActive = sessionState.protectionActive;
        nextCheckpoint.stopPrice = sessionState.stopPrice;
        nextCheckpoint.targetPrice = sessionState.targetPrice;
        nextCheckpoint.lastEntrySignalTime = sessionState.lastEntrySignalTime;
        nextCheckpoint.lastMarkTime = snapshot.serverTimeMs;
        nextCheckpoint.lastMarkPrice = snapshot.markPrice;
        if (!stateStore.save(nextCheckpoint, stateError)) {
            eventBus.publish({EventType::RISK, "BTCUSDT",
                              "PAPER_CHECKPOINT_FAILED|reason=" + stateError,
                              snapshot.markPrice, nextCheckpoint.positionQty, timestamp});
            return;
        }
        lastCheckpointMarkTimeMs = snapshot.serverTimeMs;

        interruptibleSleep(10);
    }

    eventBus.publish({EventType::DECISION, "BTCUSDT",
                      "PAPER_STOPPED|checkpoint_saved=true",
                      0.0, execution.positionQty(), "paper-market-stop"});
    std::signal(SIGINT, previousSigInt);
    std::signal(SIGTERM, previousSigTerm);
}

void Engine::run()
{
    // This project phase is PAPER-only. Fail closed before any credential
    // preflight or order-routing code can be reached.
    if (runMode == RunMode::LIVE_TRADE) {
        eventBus.publish({EventType::RISK, "ENGINE",
                          "LIVE_TRADING_DISABLED|reason=PAPER_only_validation_phase",
                          0.0, 0.0, "startup"});
        return;
    }
    if (runMode == RunMode::PAPER) {
        runPaperMarketData();
        return;
    }

    const double prices[] = {65000, 65120, 64980, 65210, 65090};
    const double fundingRates[] = {-0.0008, -0.0002, 0.0009, 0.0003, -0.0011};
    const std::int64_t t0 = 1714176000;
    if (runMode == RunMode::LIVE_TRADE) {
        if (!runLivePreflight("2026-04-27")) return;
    } else {
        userStream.attachListenKey("demo_listen_key", t0);
    }

    for (int i = 0; i < 5; i++) {
        const std::string traceId = "sim-" + std::to_string(i);
        MarketData tick{"BTCUSDT", prices[i], fundingRates[i], "2026-04-27"};
        eventBus.publish({EventType::MARKET, tick.symbol, "TICK|traceId=" + traceId, tick.markPrice, 0.0, tick.timestamp});
        for (const auto& e : userStream.maintain(t0 + i * 10, tick.timestamp)) eventBus.publish(e);

        auto signalOpt = strategy.onMarketData(tick);
        if (!signalOpt.has_value()) continue;
        const auto& signal = signalOpt.value();
        const std::string signalAction = signal.action == SignalAction::BUY ? "BUY" : (signal.action == SignalAction::SELL ? "SELL" : "HOLD");
        eventBus.publish({EventType::SIGNAL, signal.symbol, signalAction + "|traceId=" + traceId, tick.markPrice, signal.qty, tick.timestamp});

        const auto decision = riskManager.evaluate(signal, tick.markPrice, execution.positionQty(), t0 + i * 10);
        if (!decision.approved) {
            engineMetrics.riskRejections++;
            ErrorModel err{"risk", "RISK_REJECT", decision.reason, traceId, false};
            eventBus.publish({EventType::RISK, signal.symbol, err.toAction(), tick.markPrice, signal.qty, tick.timestamp});
            continue;
        }
        if (!permissionGate.allowWrite()) {
            engineMetrics.ordersDenied++;
            ErrorModel err{"execution", "WRITE_BLOCKED", permissionGate.denyReason(), traceId, false};
            eventBus.publish({EventType::RISK, signal.symbol, err.toAction(), tick.markPrice, signal.qty, tick.timestamp});
            continue;
        }

        const auto tStart = std::chrono::steady_clock::now();
        auto newOrder = execution.submitOrder(signal, tick.timestamp, traceId);
        const auto tEnd = std::chrono::steady_clock::now();
        engineMetrics.ordersSubmitted++;
        engineMetrics.totalSubmitLatencyMs += std::chrono::duration<double, std::milli>(tEnd - tStart).count();
        eventBus.publish(newOrder.orderEvent);

        if (runMode == RunMode::LIVE_TRADE) {
            const std::string side = signal.action == SignalAction::BUY ? "BUY" : "SELL";
            std::string reason;
            if (!futuresApi.validateOrderParams(signal.symbol, side, signal.qty, reason)) {
                ErrorModel err{"exchange", "ORDER_PARAM_INVALID", reason, traceId, false};
                eventBus.publish({EventType::RISK, signal.symbol, err.toAction(), tick.markPrice, signal.qty, tick.timestamp});
                continue;
            }
            const std::string clientOrderId = "ate-" + traceId + "-" + std::to_string(newOrder.orderId);
            if (!checkIdempotency(clientOrderId)) {
                ErrorModel err{"execution", "IDEMPOTENCY_DUPLICATE", clientOrderId, traceId, false};
                eventBus.publish({EventType::RISK, signal.symbol, err.toAction(), tick.markPrice, signal.qty, tick.timestamp});
                continue;
            }
            const auto placeResp = futuresApi.placeMarketOrderRaw(signal.symbol, side, signal.qty, clientOrderId);
            if (placeResp.find("\"error\"") != std::string::npos) {
                ErrorModel err{"exchange", "PLACE_ORDER_FAILED", placeResp, traceId, true};
                eventBus.publish({EventType::RISK, signal.symbol, err.toAction(), tick.markPrice, signal.qty, tick.timestamp});
                continue;
            }
            const auto exOrderId = SimpleJson::extractInt64(placeResp, "orderId").value_or(0);
            if (exOrderId > 0) {
                const auto raw = futuresApi.getOrderRaw(signal.symbol, exOrderId);
                auto report = futuresApi.parseOrderReport(raw);
                auto events = execution.reconcileWithExchangeReports({report}, tick.timestamp);
                for (const auto& e : events) eventBus.publish(e);
            }
            continue;
        }

        if (i == 4) {
            eventBus.publish(execution.rejectOrder(newOrder.orderId, "exchange_reject", tick.timestamp));
            continue;
        }

        const double partialQty = signal.qty * 0.5;
        const auto partialFill = execution.onFill(newOrder.orderId, partialQty, tick.markPrice, tick.timestamp);
        eventBus.publish(partialFill.orderEvent);
        eventBus.publish(partialFill.tradeEvent);

        if (i == 2) {
            eventBus.publish(execution.cancelOrder(newOrder.orderId, tick.timestamp));
            continue;
        }

        if (i == 0) {
            const std::string side = signal.action == SignalAction::BUY ? "BUY" : "SELL";
            const std::string wsMsg = "{\"e\":\"ORDER_TRADE_UPDATE\",\"o\":{" 
                                      "\"s\":\"" + tick.symbol + "\"," 
                                      "\"S\":\"" + side + "\"," 
                                      "\"X\":\"FILLED\"," 
                                      "\"i\":" + std::to_string(newOrder.orderId) + ","
                                      "\"t\":10001," 
                                      "\"z\":\"" + std::to_string(signal.qty) + "\"," 
                                      "\"ap\":\"" + std::to_string(tick.markPrice) + "\"}}";
            for (const auto& e : userStream.onMessage(wsMsg, tick.timestamp, t0 + i * 10)) eventBus.publish(e);
            for (const auto& e : userStream.onMessage(wsMsg, tick.timestamp, t0 + i * 10)) eventBus.publish(e);
        } else {
            const auto finalFill = execution.onFill(newOrder.orderId, signal.qty - partialQty, tick.markPrice, tick.timestamp);
            eventBus.publish(finalFill.orderEvent);
            eventBus.publish(finalFill.tradeEvent);
            riskManager.recordTradePnl(partialFill.realizedPnl + finalFill.realizedPnl);
        }

        if (riskManager.isHalted()) {
            ErrorModel err{"risk", "CIRCUIT_BREAKER", "circuit breaker active", traceId, false};
            eventBus.publish({EventType::RISK, tick.symbol, err.toAction(), tick.markPrice, 0.0, tick.timestamp});
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    eventBus.publish({EventType::RISK, "ENGINE",
                      "metrics|orders_submitted=" + std::to_string(engineMetrics.ordersSubmitted) +
                          "|orders_denied=" + std::to_string(engineMetrics.ordersDenied) +
                          "|risk_rejections=" + std::to_string(engineMetrics.riskRejections) +
                          "|avg_submit_latency_ms=" + std::to_string(engineMetrics.avgSubmitLatencyMs()),
                      0.0, 0.0, "2026-04-27"});
}
