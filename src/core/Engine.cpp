#include "core/Engine.h"
#include "core/Event.h"
#include "core/RiskConfigLoader.h"
#include <chrono>
#include <thread>
#include <vector>

Engine::Engine()
    : strategy(0.0005, 0.001),
      riskManager(RiskConfigLoader::loadFromFile("config/risk.conf", RiskConfig{})),
      execution(),
      futuresApi("", ""),
      userStream(execution,
                 ReplayGuard("runtime/replay_guard.log"),
                 [this](const std::string& key) { return futuresApi.keepAliveListenKey(key); },
                 [this]() { return futuresApi.startUserDataStream(); }) {}

void Engine::run()
{
    const double prices[] = {65000, 65120, 64980, 65210, 65090};
    const double fundingRates[] = {-0.0008, -0.0002, 0.0009, 0.0003, -0.0011};

    const std::int64_t t0 = 1714176000; // 2024-04-27 00:00:00 UTC
    userStream.attachListenKey("demo_listen_key", t0);

    for (int i = 0; i < 5; i++)
    {
        MarketData tick;
        tick.symbol = "BTCUSDT";
        tick.markPrice = prices[i];
        tick.fundingRate = fundingRates[i];
        tick.timestamp = "2026-04-27";

        Event marketEvent;
        marketEvent.type = EventType::MARKET;
        marketEvent.symbol = tick.symbol;
        marketEvent.action = "TICK";
        marketEvent.price = tick.markPrice;
        marketEvent.qty = 0;
        marketEvent.timestamp = tick.timestamp;
        eventBus.publish(marketEvent);

        auto maintenanceEvents = userStream.maintain(t0 + i * 10, tick.timestamp);
        for (const auto& e : maintenanceEvents) {
            eventBus.publish(e);
        }

        auto signalOpt = strategy.onMarketData(tick);
        if (!signalOpt.has_value()) {
            continue;
        }

        const auto& signal = signalOpt.value();
        Event signalEvent;
        signalEvent.type = EventType::SIGNAL;
        signalEvent.symbol = signal.symbol;
        signalEvent.action = (signal.action == SignalAction::BUY)
                               ? "BUY"
                               : (signal.action == SignalAction::SELL ? "SELL" : "HOLD");
        signalEvent.price = tick.markPrice;
        signalEvent.qty = signal.qty;
        signalEvent.timestamp = tick.timestamp;
        eventBus.publish(signalEvent);

        const auto decision = riskManager.evaluate(signal, tick.markPrice, execution.positionQty(), t0 + i * 10);
        if (!decision.approved) {
            Event riskEvent;
            riskEvent.type = EventType::RISK;
            riskEvent.symbol = signal.symbol;
            riskEvent.action = decision.reason;
            riskEvent.price = tick.markPrice;
            riskEvent.qty = signal.qty;
            riskEvent.timestamp = tick.timestamp;
            eventBus.publish(riskEvent);
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }

        auto newOrderReport = execution.submitOrder(signal, tick.timestamp);
        eventBus.publish(newOrderReport.orderEvent);

        if (i == 4) {
            auto rejectEvent = execution.rejectOrder(newOrderReport.orderId, "exchange_reject", tick.timestamp);
            eventBus.publish(rejectEvent);
            continue;
        }

        const double partialQty = signal.qty * 0.5;
        const auto partialFill = execution.onFill(newOrderReport.orderId, partialQty, tick.markPrice, tick.timestamp);
        eventBus.publish(partialFill.orderEvent);
        eventBus.publish(partialFill.tradeEvent);

        if (i == 2) {
            auto cancelEvent = execution.cancelOrder(newOrderReport.orderId, tick.timestamp);
            eventBus.publish(cancelEvent);
            continue;
        }

        if (i == 0) {
            // Websocket reconciliation path with idempotent replay handling.
            const std::string side = (signal.action == SignalAction::BUY) ? "BUY" : "SELL";
            const std::string wsMsg = "{\"e\":\"ORDER_TRADE_UPDATE\",\"o\":{"
                                      "\"s\":\"" + tick.symbol + "\","
                                      "\"S\":\"" + side + "\","
                                      "\"X\":\"FILLED\","
                                      "\"i\":" + std::to_string(newOrderReport.orderId) + ","
                                      "\"t\":10001,"
                                      "\"z\":\"" + std::to_string(signal.qty) + "\","
                                      "\"ap\":\"" + std::to_string(tick.markPrice) + "\"}}";

            auto events1 = userStream.onMessage(wsMsg, tick.timestamp, t0 + i * 10);
            auto events2 = userStream.onMessage(wsMsg, tick.timestamp, t0 + i * 10); // duplicate replay
            for (const auto& e : events1) eventBus.publish(e);
            for (const auto& e : events2) eventBus.publish(e);
        } else {
            const auto finalFill = execution.onFill(newOrderReport.orderId,
                                                    signal.qty - partialQty,
                                                    tick.markPrice,
                                                    tick.timestamp);
            eventBus.publish(finalFill.orderEvent);
            eventBus.publish(finalFill.tradeEvent);
            riskManager.recordTradePnl(partialFill.realizedPnl + finalFill.realizedPnl);
        }

        if (riskManager.isHalted()) {
            Event riskEvent;
            riskEvent.type = EventType::RISK;
            riskEvent.symbol = tick.symbol;
            riskEvent.action = "circuit breaker active";
            riskEvent.price = tick.markPrice;
            riskEvent.qty = 0.0;
            riskEvent.timestamp = tick.timestamp;
            eventBus.publish(riskEvent);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}
