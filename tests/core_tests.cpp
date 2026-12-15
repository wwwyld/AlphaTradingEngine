#include "core/Execution.h"
#include "core/RiskConfigLoader.h"
#include "core/RiskManager.h"
#include "core/RunMode.h"
#include "core/TradePermissionGate.h"
#include "core/ErrorModel.h"
#include "exchange/FuturesAPI.h"
#include "exchange/KlineParser.h"
#include "exchange/BinanceMarketDataFeed.h"
#include "exchange/SymbolFilters.h"
#include "exchange/BinanceUserStream.h"
#include "strategies/FundingRateStrategy.h"
#include "utils/Signer.h"
#include "utils/SimpleJson.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>

namespace {


class MockWebSocketConnector : public IWebSocketConnector {
public:
    bool connect(const std::string&) override {
        connectCalls++;
        connected = true;
        return true;
    }
    bool sendText(const std::string&) override { return true; }
    bool pollText(std::string&) override { return false; }
    void disconnect() override { connected = false; }
    bool isConnected() const override { return connected; }

    int connectCalls = 0;
    bool connected = false;
};

int testRiskManager() {
    RiskManager risk(RiskConfig{0.01, 100.0, 2, 2, 50.0});

    Signal hold{"BTCUSDT", SignalAction::HOLD, 0.0, 0.001, ""};
    auto d1 = risk.evaluate(hold, 65000.0, 0.0, 1000);
    if (d1.approved) return 1;

    Signal oversize{"BTCUSDT", SignalAction::BUY, 1.0, 0.02, ""};
    auto d2 = risk.evaluate(oversize, 65000.0, 0.0, 1001);
    if (d2.approved || d2.reason != "position limit exceeded") return 2;

    Signal ok{"BTCUSDT", SignalAction::BUY, 1.0, 0.001, ""};
    auto d3 = risk.evaluate(ok, 65000.0, 0.0, 1002);
    if (!d3.approved) return 3;

    auto d4 = risk.evaluate(ok, 65000.0, 0.001, 1003);
    if (!d4.approved) return 4;

    auto d5 = risk.evaluate(ok, 65000.0, 0.002, 1004);
    if (d5.approved || d5.reason != "order rate limit exceeded") return 5;

    risk.recordTradePnl(-30.0);
    risk.recordTradePnl(-25.0);
    if (!risk.isHalted()) return 6;

    auto d6 = risk.evaluate(ok, 65000.0, 0.0, 1070);
    if (d6.approved || d6.reason != "circuit breaker active") return 7;

    risk.resetDaily();
    auto d7 = risk.evaluate(ok, 65000.0, 0.0, 2000);
    if (!d7.approved) return 8;

    return 0;
}

int testExecutionStateMachineAndRecovery() {
    const std::string statePath = "test_execution_state.csv";
    std::filesystem::remove(statePath);
    {
        Execution exec(statePath);

        Signal buy{"BTCUSDT", SignalAction::BUY, 1.0, 1.0, ""};
        auto newOrder = exec.submitOrder(buy, "2026-04-27");
        if (newOrder.orderStatus != OrderStatus::NEW) return 1;

        auto f1 = exec.onFill(newOrder.orderId, 0.4, 100.0, "2026-04-27");
        if (f1.orderStatus != OrderStatus::PARTIALLY_FILLED) return 2;

        // restart recovery: unfinished order should reload
        Execution recovered(statePath);
        auto opens = recovered.openOrders();
        if (opens.size() != 1) return 3;
        if (opens[0].status != OrderStatus::PARTIALLY_FILLED) return 4;

        // reconcile to FILLED using exchange report
        std::vector<ExchangeOrderReport> reports{{newOrder.orderId, "BTCUSDT", "BUY", 1.0, 110.0, OrderStatus::FILLED}};
        auto events = recovered.reconcileWithExchangeReports(reports, "2026-04-27");
        if (events.size() < 2) return 5;
        if (!recovered.openOrders().empty()) return 6;

        // cancel flow
        auto order2 = recovered.submitOrder(buy, "2026-04-27");
        auto cancelEvent = recovered.cancelOrder(order2.orderId, "2026-04-27");
        if (cancelEvent.action.find("CANCELED") == std::string::npos) return 7;

        // reject flow
        auto order3 = recovered.submitOrder(buy, "2026-04-27");
        auto rejectEvent = recovered.rejectOrder(order3.orderId, "exchange_reject", "2026-04-27");
        if (rejectEvent.action.find("REJECTED") == std::string::npos) return 8;

        // unknown order reconciliation should emit risk event
        std::vector<ExchangeOrderReport> unknown{{99999, "BTCUSDT", "BUY", 0.1, 100.0, OrderStatus::FILLED}};
        auto ev2 = recovered.reconcileWithExchangeReports(unknown, "2026-04-27");
        if (ev2.empty() || ev2[0].type != EventType::RISK) return 9;
    }

    {
        std::ofstream corrupt(statePath, std::ios::trunc);
        corrupt << "BROKEN,TRUNCATED\\n";
    }
    bool rejectedCorruptJournal = false;
    try {
        Execution invalid(statePath);
    } catch (const std::runtime_error&) {
        rejectedCorruptJournal = true;
    }
    std::filesystem::remove(statePath);
    if (!rejectedCorruptJournal) return 10;

    return 0;
}

int testFundingRateStrategy() {
    FundingRateStrategy strategy(0.0005, 0.001);

    MarketData md1{"BTCUSDT", 65000.0, -0.0007, "2026-04-27"};
    auto s1 = strategy.onMarketData(md1);
    if (!s1.has_value() || s1->action != SignalAction::BUY) return 1;

    MarketData md2{"BTCUSDT", 65100.0, 0.0008, "2026-04-27"};
    auto s2 = strategy.onMarketData(md2);
    if (!s2.has_value() || s2->action != SignalAction::SELL) return 2;

    return 0;
}

int testSignerAndSimpleJson() {
    const auto sig = Signer::hmacSha256Hex("secret", "timestamp=1");
    if (sig.size() != 64) return 1;

    const std::string payload = R"({"serverTime":123456789,"foo":"bar"})";
    auto ts = SimpleJson::extractInt64(payload, "serverTime");
    if (!ts.has_value() || ts.value() != 123456789LL) return 2;
    if (!SimpleJson::hasKey(payload, "foo")) return 3;

    return 0;
}



int testWebsocketIdempotentReplay() {
    Execution exec("test_ws_state.csv");
    ReplayGuard guard("test_replay_guard.log");

    int keepAliveCalls = 0;
    auto mock = std::make_unique<MockWebSocketConnector>();
    auto* mockPtr = mock.get();

    BinanceUserStream ws(exec,
                         std::move(guard),
                         [&](const std::string&) {
                             keepAliveCalls++;
                             return true;
                         },
                         []() { return std::string(); },
                         std::move(mock));

    ws.attachListenKey("lk", 0);
    if (mockPtr->connectCalls != 1) return 1;

    Signal buy{"BTCUSDT", SignalAction::BUY, 1.0, 1.0, ""};
    auto newOrder = exec.submitOrder(buy, "2026-04-27");

    const std::string msg =
        std::string("{\"e\":\"ORDER_TRADE_UPDATE\",\"o\":{\"s\":\"BTCUSDT\",\"S\":\"BUY\",\"X\":\"FILLED\",\"i\":" + std::to_string(newOrder.orderId) + ",\"t\":5001,\"z\":\"1.0\",\"ap\":\"100\"}}");

    auto e1 = ws.onMessage(msg, "2026-04-27", 10);
    if (e1.size() < 2) return 2;

    auto e2 = ws.onMessage(msg, "2026-04-27", 10);
    if (e2.empty()) return 3;
    if (e2[0].action.find("replay_duplicate_skipped") == std::string::npos) return 4;

    auto m1 = ws.maintain(1801, "2026-04-27");
    if (m1.empty()) return 5;
    if (keepAliveCalls != 1) return 6;

    bool sawStale = false;
    for (const auto& e : m1) {
        if (e.action == "ws_stale_reconnect_scheduled") sawStale = true;
    }
    if (!sawStale) return 7;

    auto m2 = ws.maintain(1900, "2026-04-27");
    bool sawResub = false;
    for (const auto& e : m2) {
        if (e.action == "ws_resubscribed") sawResub = true;
    }
    if (!sawResub) return 8;

    return 0;
}


int testListenKeyRotateOnKeepaliveFailure() {
    Execution exec("test_ws_state_rotate.csv");
    ReplayGuard guard("test_replay_guard_rotate.log");

    int keepAliveCalls = 0;
    int renewCalls = 0;
    auto mock = std::make_unique<MockWebSocketConnector>();
    auto* mockPtr = mock.get();

    BinanceUserStream ws(exec,
                         std::move(guard),
                         [&](const std::string&) {
                             keepAliveCalls++;
                             return false;
                         },
                         [&]() {
                             renewCalls++;
                             return std::string("lk_new");
                         },
                         std::move(mock));

    ws.attachListenKey("lk_old", 0);
    auto events = ws.maintain(1801, "2026-04-27");

    bool rotated = false;
    for (const auto& e : events) {
        if (e.action == "listenKey_rotated_resubscribed") rotated = true;
    }

    if (keepAliveCalls != 1) return 1;
    if (renewCalls != 1) return 2;
    if (!rotated) return 3;
    if (mockPtr->connectCalls < 2) return 4; // initial + switched key reconnect

    return 0;
}


int testBufferedReplayOrderingDuringSwitch() {
    Execution exec("test_ws_state_buffer.csv");

    {
        ReplayGuard guard("test_replay_guard_buffer.log");
        auto mock = std::make_unique<MockWebSocketConnector>();
        BinanceUserStream ws(exec,
                             std::move(guard),
                             [&](const std::string&) { return false; },
                             []() { return std::string(); },
                             std::move(mock),
                             2,
                             "test_replay_buffer.csv");

        ws.attachListenKey("lk", 0);

        Signal buy{"BTCUSDT", SignalAction::BUY, 1.0, 1.0, ""};
        auto o1 = exec.submitOrder(buy, "2026-04-27");
        auto o2 = exec.submitOrder(buy, "2026-04-27");

        // trigger keepalive failure -> switching state
        ws.maintain(1801, "2026-04-27");

        const std::string m3 = std::string("{\"e\":\"ORDER_TRADE_UPDATE\",\"o\":{\"s\":\"BTCUSDT\",\"S\":\"BUY\",\"X\":\"FILLED\",\"i\":" + std::to_string(o2.orderId) + ",\"t\":3,\"z\":\"1.0\",\"ap\":\"101\"}}");
        const std::string m2 = std::string("{\"e\":\"ORDER_TRADE_UPDATE\",\"o\":{\"s\":\"BTCUSDT\",\"S\":\"BUY\",\"X\":\"FILLED\",\"i\":" + std::to_string(o1.orderId) + ",\"t\":2,\"z\":\"1.0\",\"ap\":\"100\"}}");
        const std::string m1 = std::string("{\"e\":\"ORDER_TRADE_UPDATE\",\"o\":{\"s\":\"BTCUSDT\",\"S\":\"BUY\",\"X\":\"FILLED\",\"i\":" + std::to_string(o1.orderId) + ",\"t\":1,\"z\":\"1.0\",\"ap\":\"99\"}}");

        ws.onMessage(m3, "2026-04-27", 1802);
        ws.onMessage(m2, "2026-04-27", 1803);
        auto w = ws.onMessage(m1, "2026-04-27", 1804);
        bool warned = false;
        for (const auto& e : w) {
            if (e.action == "buffer_capacity_warning_dropped_oldest") warned = true;
        }
        if (!warned) return 1;
    }

    // restart: load buffered messages from disk and replay after reconnect
    ReplayGuard guard2("test_replay_guard_buffer.log");
    auto mock2 = std::make_unique<MockWebSocketConnector>();
    BinanceUserStream ws2(exec,
                          std::move(guard2),
                          [&](const std::string&) { return true; },
                          []() { return std::string(); },
                          std::move(mock2),
                          2,
                          "test_replay_buffer.csv");

    ws2.attachListenKey("lk", 0);
    ws2.maintain(70, "2026-04-27");  // stale -> switching
    auto replayed = ws2.maintain(80, "2026-04-27"); // reconnect + replay from disk

    bool sawResub = false;
    bool sawOrderEvent = false;
    for (const auto& e : replayed) {
        if (e.action == "ws_resubscribed") sawResub = true;
        if (e.action.find("|id=") != std::string::npos) sawOrderEvent = true;
    }

    if (!sawResub) return 2;
    if (!sawOrderEvent) return 3;

    return 0;
}

int testKlineParsingAndValidation() {
    const std::string raw = R"([[1000,"65000.0","65100.0","64900.0","65050.0","12.5",1999],[2000,"65050.0","65200.0","65000.0","65150.0","9.0",2999]])";
    const auto series = exchange::parseBinanceKlines("BTCUSDT", "15m", raw);
    if (!series.isValid() || series.candles.size() != 2) return 1;
    if (series.candles[0].openTimeMs != 1000 || series.candles[1].closeTimeMs != 2999) return 2;
    if (std::fabs(series.candles[0].volume - 12.5) > 1e-12) return 3;
    const auto closedAt2500 = exchange::retainClosedKlines(series, 2500);
    if (!closedAt2500.isValid() || closedAt2500.candles.size() != 1) return 6;
    if (closedAt2500.candles.back().closeTimeMs != 1999) return 7;
    const auto closedAt3000 = exchange::retainClosedKlines(series, 3000);
    if (!closedAt3000.isValid() || closedAt3000.candles.size() != 2) return 8;
    if (exchange::klineIntervalDurationMs("15m") != 900000LL ||
        exchange::klineIntervalDurationMs("1h") != 3600000LL ||
        exchange::klineIntervalDurationMs("4h") != 14400000LL ||
        exchange::klineIntervalDurationMs("2h") != 0) return 9;
    const auto malformed = exchange::parseBinanceKlines("BTCUSDT", "15m", R"([[1000,"65000","64900","65100","65050","12.5",1999]])");
    if (malformed.isValid()) return 4;
    const auto unordered = exchange::parseBinanceKlines("BTCUSDT", "15m", R"([[2000,"65000","65100","64900","65050","12.5",2999],[1000,"65050","65200","65000","65150","9.0",3999]])");
    if (unordered.isValid()) return 5;
    return 0;
}

int testMarketSnapshotValidation() {
    exchange::BinanceMarketSnapshot snapshot;
    snapshot.serverTimeMs = 5000;
    snapshot.markPrice = 65000.0;
    const std::string raw = R"([[1000,"65000","65100","64900","65050","12.5",1999],[2000,"65050","65200","65000","65150","9.0",2999]])";
    snapshot.m15 = exchange::retainClosedKlines(
        exchange::parseBinanceKlines("BTCUSDT", "15m", raw), 5000);
    snapshot.h1 = exchange::retainClosedKlines(
        exchange::parseBinanceKlines("BTCUSDT", "1h", raw), 5000);
    snapshot.h4 = exchange::retainClosedKlines(
        exchange::parseBinanceKlines("BTCUSDT", "4h", raw), 5000);
    if (!snapshot.isValid()) return 1;
    snapshot.markPrice = 0.0;
    if (snapshot.isValid()) return 2;
    return 0;
}

int testExchangeSymbolFiltersAndMarkPrice() {
    const std::string info = R"({"symbols":[{"symbol":"ETHUSDT","filters":[{"filterType":"LOT_SIZE","minQty":"0.01","stepSize":"0.01"}]},{"symbol":"BTCUSDT","filters":[{"filterType":"PRICE_FILTER","tickSize":"0.10"},{"filterType":"LOT_SIZE","minQty":"0.001","stepSize":"0.001"}]}]})";
    const auto filters = exchange::parseSymbolFilters(info, "BTCUSDT");
    if (!filters.isValid()) return 1;
    if (std::fabs(filters.quantityStep - 0.001) > 1e-12) return 2;
    if (std::fabs(filters.minQuantity - 0.001) > 1e-12) return 3;
    if (exchange::parseSymbolFilters(info, "XRPUSDT").isValid()) return 4;
    const auto mark = FuturesAPI::parseMarkPrice(R"({"symbol":"BTCUSDT","markPrice":"65123.45"})");
    if (!mark || std::fabs(*mark - 65123.45) > 1e-9) return 5;
    if (FuturesAPI::parseMarkPrice(R"({"symbol":"BTCUSDT","markPrice":"0"})")) return 6;
    return 0;
}

int testFundingRateHistoryParsing() {
    const std::string raw = R"([{"symbol":"BTCUSDT","fundingTime":1710000000000,"fundingRate":"0.0001","markPrice":"50000.0"},{"symbol":"ETHUSDT","fundingTime":1710000000000,"fundingRate":"0.0002","markPrice":"3000"},{"symbol":"BTCUSDT","fundingTime":1710000000000,"fundingRate":"0.0001","markPrice":"50000.0"},{"symbol":"BTCUSDT","fundingTime":1710000288000,"fundingRate":"-0.0002","markPrice":"50100.0"}])";
    const auto events = FuturesAPI::parseFundingRateHistory(raw, "BTCUSDT");
    if (events.size() != 2) return 1;
    if (events[0].fundingTimeMs != 1710000000000LL || std::fabs(events[0].fundingRate - 0.0001) > 1e-12 ||
        std::fabs(events[0].markPrice - 50000.0) > 1e-9) return 2;
    if (events[1].fundingTimeMs <= events[0].fundingTimeMs || events[1].fundingRate >= 0.0) return 3;
    if (!FuturesAPI::parseFundingRateHistory(R"({"code":-1121,"msg":"bad symbol"})", "BTCUSDT").empty()) return 4;
    return 0;
}

int testExchangeReportParsing() {
    FuturesAPI api("k", "s");
    const std::string raw = R"({"orderId":42,"symbol":"BTCUSDT","side":"BUY","executedQty":"0.250","avgPrice":"65010.5","status":"PARTIALLY_FILLED"})";
    auto report = api.parseOrderReport(raw);
    if (report.orderId != 42) return 1;
    if (report.symbol != "BTCUSDT") return 2;
    if (report.side != "BUY") return 3;
    if (std::fabs(report.filledQty - 0.25) > 1e-12) return 4;
    if (std::fabs(report.avgFillPrice - 65010.5) > 1e-12) return 5;
    if (report.status != OrderStatus::PARTIALLY_FILLED) return 6;
    return 0;
}

int testRiskConfigLoader() {
    const std::string path = "test_risk.conf";
    {
        std::ofstream ofs(path);
        ofs << "max_abs_position_qty=0.02\n";
        ofs << "max_order_notional=300\n";
        ofs << "max_orders_per_minute=7\n";
        ofs << "max_consecutive_losses=4\n";
        ofs << "max_daily_loss=150\n";
    }

    RiskConfig cfg = RiskConfigLoader::loadFromFile(path, RiskConfig{});
    if (std::fabs(cfg.maxAbsPositionQty - 0.02) > 1e-12) return 1;
    if (std::fabs(cfg.maxOrderNotional - 300.0) > 1e-12) return 2;
    if (cfg.maxOrdersPerMinute != 7) return 3;
    if (cfg.maxConsecutiveLosses != 4) return 4;
    if (std::fabs(cfg.maxDailyLoss - 150.0) > 1e-12) return 5;

    return 0;
}

} // namespace


int testRunModeAndPermissionGate() {
    if (runModeFromString("paper") != RunMode::PAPER) return 1;
    if (runModeFromString("live_trade") != RunMode::LIVE_TRADE) return 2;
    if (tryParseRunMode("bad_mode").has_value()) return 5;
    TradePermissionGate paperGate(RunMode::PAPER);
    if (paperGate.allowWrite()) return 3;
    TradePermissionGate liveGate(RunMode::LIVE_TRADE);
    if (!liveGate.allowWrite()) return 4;
    return 0;
}

int testErrorModelFormat() {
    ErrorModel err{"execution", "WRITE_BLOCKED", "blocked", "trace-1", false};
    const auto text = err.toAction();
    if (text.find("module=execution") == std::string::npos) return 1;
    if (text.find("code=WRITE_BLOCKED") == std::string::npos) return 2;
    if (text.find("traceId=trace-1") == std::string::npos) return 3;
    if (text.find("retryable=false") == std::string::npos) return 4;
    return 0;
}

int testRiskConfigLoaderProfile() {
    std::filesystem::create_directories("test_config/live");
    {
        std::ofstream ofs("test_config/risk.conf");
        ofs << "max_orders_per_minute=3\n";
    }
    {
        std::ofstream ofs("test_config/live/risk.conf");
        ofs << "max_orders_per_minute=9\n";
    }

    auto liveCfg = RiskConfigLoader::loadFromProfile("live", RiskConfig{}, "test_config");
    if (liveCfg.maxOrdersPerMinute != 9) return 1;

    auto missingCfg = RiskConfigLoader::loadFromProfile("paper", RiskConfig{}, "test_config");
    if (missingCfg.maxOrdersPerMinute != 3) return 2;
    return 0;
}
int main() {
    if (int rc = testRiskManager(); rc != 0) {
        std::cerr << "testRiskManager failed: " << rc << "\n";
        return rc;
    }
    if (int rc = testExecutionStateMachineAndRecovery(); rc != 0) {
        std::cerr << "testExecutionStateMachineAndRecovery failed: " << rc << "\n";
        return rc;
    }
    if (int rc = testFundingRateStrategy(); rc != 0) {
        std::cerr << "testFundingRateStrategy failed: " << rc << "\n";
        return rc;
    }
    if (int rc = testSignerAndSimpleJson(); rc != 0) {
        std::cerr << "testSignerAndSimpleJson failed: " << rc << "\n";
        return rc;
    }
    if (int rc = testWebsocketIdempotentReplay(); rc != 0) {
        std::cerr << "testWebsocketIdempotentReplay failed: " << rc << "\n";
        return rc;
    }
    if (int rc = testListenKeyRotateOnKeepaliveFailure(); rc != 0) {
        std::cerr << "testListenKeyRotateOnKeepaliveFailure failed: " << rc << "\n";
        return rc;
    }
    if (int rc = testBufferedReplayOrderingDuringSwitch(); rc != 0) {
        std::cerr << "testBufferedReplayOrderingDuringSwitch failed: " << rc << "\n";
        return rc;
    }
    if (int rc = testKlineParsingAndValidation(); rc != 0) {
        std::cerr << "testKlineParsingAndValidation failed: " << rc << "\n";
        return rc;
    }
    if (int rc = testMarketSnapshotValidation(); rc != 0) {
        std::cerr << "testMarketSnapshotValidation failed: " << rc << "\n";
        return rc;
    }
    if (int rc = testExchangeSymbolFiltersAndMarkPrice(); rc != 0) {
        std::cerr << "testExchangeSymbolFiltersAndMarkPrice failed: " << rc << "\n";
        return rc;
    }
    if (int rc = testFundingRateHistoryParsing(); rc != 0) {
        std::cerr << "testFundingRateHistoryParsing failed: " << rc << "\\n";
        return rc;
    }
    if (int rc = testExchangeReportParsing(); rc != 0) {
        std::cerr << "testExchangeReportParsing failed: " << rc << "\n";
        return rc;
    }
    if (int rc = testRiskConfigLoader(); rc != 0) {
        std::cerr << "testRiskConfigLoader failed: " << rc << "\n";
        return rc;
    }

    std::cout << "all core tests passed\n";
    return 0;
}
