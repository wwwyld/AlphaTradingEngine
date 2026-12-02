#include "core/Engine.h"
#include "core/ErrorModel.h"
#include "core/Event.h"
#include "core/RiskConfigLoader.h"
#include "utils/SimpleJson.h"
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <thread>
#include <vector>

Engine::Engine(std::string profile, RunMode runMode)
    : profile(std::move(profile)),
      runMode(runMode),
      permissionGate(this->runMode),
      strategy(0.0005, 0.001),
      riskManager(RiskConfigLoader::loadFromProfile(this->profile, RiskConfig{})),
      execution(),
      futuresApi(std::getenv("BINANCE_API_KEY") ? std::getenv("BINANCE_API_KEY") : "",
                 std::getenv("BINANCE_API_SECRET") ? std::getenv("BINANCE_API_SECRET") : ""),
      userStream(execution,
                 ReplayGuard("runtime/replay_guard.log"),
                 [this](const std::string& key) { return futuresApi.keepAliveListenKey(key); },
                 [this]() { return futuresApi.startUserDataStream(); }),
      accountManager(0.0),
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

void Engine::run()
{
    // Live execution is deliberately fail-closed until a verified live market-data
    // source and production execution safeguards are implemented and tested.
    if (runMode == RunMode::LIVE_TRADE && !liveTradingSupported()) {
        eventBus.publish({EventType::RISK, "ENGINE",
                          "LIVE_TRADING_DISABLED|reason=real_market_data_and_safety_validation_not_ready",
                          0.0, 0.0, "startup"});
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
        Signal signal = signalOpt.value();
        const double currentPosition = execution.positionQty();
        const double side = signal.action == SignalAction::BUY ? 1.0 : -1.0;
        const double projectedPosition = currentPosition + side * signal.qty;
        const bool increasesExposure = signal.action != SignalAction::HOLD &&
            std::abs(projectedPosition) > std::abs(currentPosition) + 1e-12;
        if (increasesExposure) {
            const double entryPrice = signal.entryPrice > 0.0 ? signal.entryPrice : tick.markPrice;
            if (!std::isfinite(signal.stopPrice) || signal.stopPrice <= 0.0 ||
                (signal.action == SignalAction::BUY && signal.stopPrice >= entryPrice) ||
                (signal.action == SignalAction::SELL && signal.stopPrice <= entryPrice)) {
                engineMetrics.riskRejections++;
                eventBus.publish({EventType::RISK, signal.symbol,
                    "RISK_REJECT|reason=opening_signal_missing_or_invalid_stop|traceId=" + traceId,
                    tick.markPrice, signal.qty, tick.timestamp});
                continue;
            }
            const auto sizing = riskManager.calculatePositionSize(entryPrice, signal.stopPrice);
            if (!sizing.approved) {
                engineMetrics.riskRejections++;
                eventBus.publish({EventType::RISK, signal.symbol,
                    "RISK_REJECT|reason=" + sizing.reason + "|traceId=" + traceId,
                    tick.markPrice, signal.qty, tick.timestamp});
                continue;
            }
            signal.qty = std::min(signal.qty > 0.0 ? signal.qty : sizing.quantity, sizing.quantity);
            signal.entryPrice = entryPrice;
        }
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
