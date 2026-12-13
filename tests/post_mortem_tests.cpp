#include "research/PostMortem.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
Event makeEvent(EventType type, const std::string& symbol, const std::string& action,
                double price, double qty, const std::string& timestamp,
                const std::string& correlation, const std::string& strategy = "test",
                const std::string& version = "1.2.3") {
    Event event{type, symbol, action, price, qty, timestamp};
    event.eventId = "id-" + timestamp + "-" + action;
    event.correlationId = correlation;
    event.source = "unit-test";
    event.strategyId = strategy;
    event.strategyVersion = version;
    return event;
}

int testLosingLongTradeIsExplainedByMarkout() {
    std::vector<Event> events{
        makeEvent(EventType::MARKET, "BTCUSDT", "TICK", 100.0, 0.0, "1000", "m1"),
        makeEvent(EventType::SIGNAL, "BTCUSDT", "BUY|candle_open_ms=1797033600000", 100.0, 1.0, "1000", "trade-1"),
        makeEvent(EventType::ORDER, "BTCUSDT", "BUY|NEW|id=1", 0.0, 1.0, "1000", "trade-1"),
        makeEvent(EventType::TRADE, "BTCUSDT", "BUY|id=1", 101.0, 1.0, "1001", "trade-1"),
        makeEvent(EventType::MARKET, "BTCUSDT", "TICK", 96.0, 0.0, "1002", "m2")
    };
    const auto report = research::PostMortemEngine{}.analyze(events);
    if (report.summary.episodeCount != 1 || report.summary.negativeMarkoutCount != 1) return 1;
    const auto& episode = report.episodes.front();
    if (episode.strategyId != "test" || episode.strategyVersion != "1.2.3") return 2;
    if (episode.averageFillPrice != 101.0 || episode.lastMarkPrice != 96.0) return 3;
    if (episode.markoutPnl != -5.0 || episode.estimatedSlippageCost != 1.0) return 4;
    if (episode.outcome != research::EpisodeOutcome::NEGATIVE_MARKOUT) return 5;
    return 0;
}

int testShortTradeAndInsufficientEvidence() {
    std::vector<Event> events{
        makeEvent(EventType::SIGNAL, "ETHUSDT", "SELL", 50.0, 2.0, "2000", "short-1"),
        makeEvent(EventType::TRADE, "ETHUSDT", "SELL|id=2", 49.0, 2.0, "2001", "short-1"),
        makeEvent(EventType::MARKET, "ETHUSDT", "TICK", 52.0, 0.0, "2002", "m3"),
        makeEvent(EventType::SIGNAL, "SOLUSDT", "BUY", 10.0, 1.0, "3000", "no-mark"),
        makeEvent(EventType::TRADE, "SOLUSDT", "BUY|id=3", 10.0, 1.0, "3001", "no-mark")
    };
    const auto report = research::PostMortemEngine{}.analyze(events);
    if (report.summary.episodeCount != 2) return 1;
    if (report.summary.negativeMarkoutCount != 1) return 2;
    if (report.summary.insufficientDataCount != 1) return 3;
    if (report.episodes[0].markoutPnl != -6.0) return 4;
    if (report.episodes[1].outcome != research::EpisodeOutcome::INSUFFICIENT_DATA) return 5;
    return 0;
}

int testRiskRejectedSignal() {
    std::vector<Event> events{
        makeEvent(EventType::SIGNAL, "BTCUSDT", "BUY", 100.0, 0.5, "4000", "rejected"),
        makeEvent(EventType::RISK, "BTCUSDT", "error|module=risk|code=RISK_REJECT|retryable=false|traceId=t1|msg=position_limit", 100.0, 0.5, "4000", "rejected")
    };
    const auto report = research::PostMortemEngine{}.analyze(events);
    if (report.summary.rejectedCount != 1) return 1;
    if (report.episodes[0].outcome != research::EpisodeOutcome::REJECTED) return 2;
    return 0;
}

int testObserveOnlyIsNotMisclassifiedAsRiskRejected() {
    std::vector<Event> events{
        makeEvent(EventType::SIGNAL, "BTCUSDT", "BUY", 100.0, 1.0, "4500", "observe"),
        makeEvent(EventType::RISK, "BTCUSDT", "error|module=execution|code=OBSERVE_ONLY|retryable=false", 100.0, 1.0, "4500", "observe")
    };
    const auto report = research::PostMortemEngine{}.analyze(events);
    return report.summary.rejectedCount == 0 && report.summary.unfilledCount == 1 ? 0 : 1;
}

int testDuplicateSignalCorrelationRejected() {
    std::vector<Event> events{
        makeEvent(EventType::SIGNAL, "BTCUSDT", "BUY", 100.0, 1.0, "5000", "duplicate"),
        makeEvent(EventType::SIGNAL, "BTCUSDT", "SELL", 100.0, 1.0, "5001", "duplicate")
    };
    bool rejected = false;
    try {
        (void)research::PostMortemEngine{}.analyze(events);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    return rejected ? 0 : 1;
}
}

int main() {
    if (const int rc = testLosingLongTradeIsExplainedByMarkout(); rc != 0) {
        std::cerr << "testLosingLongTradeIsExplainedByMarkout failed: " << rc << "\n";
        return rc;
    }
    if (const int rc = testShortTradeAndInsufficientEvidence(); rc != 0) {
        std::cerr << "testShortTradeAndInsufficientEvidence failed: " << rc << "\n";
        return 10 + rc;
    }
    if (const int rc = testRiskRejectedSignal(); rc != 0) {
        std::cerr << "testRiskRejectedSignal failed: " << rc << "\n";
        return 20 + rc;
    }
    if (const int rc = testObserveOnlyIsNotMisclassifiedAsRiskRejected(); rc != 0) {
        std::cerr << "testObserveOnlyIsNotMisclassifiedAsRiskRejected failed: " << rc << "\n";
        return 25 + rc;
    }
    if (const int rc = testDuplicateSignalCorrelationRejected(); rc != 0) {
        std::cerr << "testDuplicateSignalCorrelationRejected failed: " << rc << "\n";
        return 30 + rc;
    }
    std::cout << "all post mortem tests passed\n";
    return 0;
}
