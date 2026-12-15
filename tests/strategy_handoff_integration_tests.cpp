#include "execution/PaperBroker.h"
#include "market/StrategyHandoff.h"

#include <cmath>
#include <cstdio>
#include <iostream>

namespace {
bool near(double a, double b, double tolerance = 1e-9) {
    return std::abs(a - b) <= tolerance;
}

bool execute(execution::PaperBroker& broker, Execution& journal,
             account::AccountManager& account, SignalAction action,
             double quantity, double referencePrice, const char* timestamp) {
    Signal signal;
    signal.symbol = "BTCUSDT";
    signal.action = action;
    signal.qty = quantity;
    const auto result = broker.execute(journal, account, signal, referencePrice, timestamp);
    return result.approved && journal.openOrders().empty();
}

int testTrendToDowntrendWaitsForFlat() {
    const char* journalPath = "test_strategy_handoff_execution.csv";
    std::remove(journalPath);
    {
        account::AccountManager account(10000.0);
        Execution journal(journalPath);
        execution::PaperBroker broker;
        market::StrategyHandoffController handoff(market::Regime::Uptrend);

        market::HandoffContext context;
        context.openOrdersReconciled = true;
        auto permission = handoff.evaluate(context);
        if (!permission.canOpenNewPosition ||
            permission.activeStrategy != market::StrategyId::TrendLong) return 1;

        if (!execute(broker, journal, account, SignalAction::BUY, 0.01, 50000.0, "entry-long"))
            return 2;
        const auto* position = account.positions().get("BTCUSDT");
        if (position == nullptr || !near(position->quantity, 0.01)) return 3;

        handoff.request(market::Regime::Downtrend);
        context.positionFlat = false;
        context.existingPositionProtected = true;
        permission = handoff.evaluate(context);
        if (permission.canOpenNewPosition ||
            permission.status != market::HandoffStatus::WaitingForFlatPosition ||
            permission.activeStrategy != market::StrategyId::TrendLong ||
            permission.pendingStrategy != market::StrategyId::TrendShort) return 4;

        // A handoff must not reverse or add exposure while the old position is open.
        if (!near(journal.positionQty(), 0.01) || !journal.openOrders().empty()) return 5;

        if (!execute(broker, journal, account, SignalAction::SELL, 0.01, 49500.0, "exit-long"))
            return 6;
        position = account.positions().get("BTCUSDT");
        if (position != nullptr && !near(position->quantity, 0.0)) return 7;
        if (!near(journal.positionQty(), 0.0)) return 8;

        context.positionFlat = true;
        context.riskHalted = true;
        permission = handoff.evaluate(context);
        if (permission.status != market::HandoffStatus::BlockedByRisk ||
            permission.canOpenNewPosition) return 9;

        context.riskHalted = false;
        context.openOrdersReconciled = false;
        permission = handoff.evaluate(context);
        if (permission.status != market::HandoffStatus::WaitingForOrderReconciliation ||
            permission.canOpenNewPosition) return 10;

        context.openOrdersReconciled = true;
        permission = handoff.evaluate(context);
        if (permission.status != market::HandoffStatus::Activated ||
            !permission.canOpenNewPosition ||
            permission.activeStrategy != market::StrategyId::TrendShort ||
            handoff.pendingStrategy() != market::StrategyId::None) return 11;

        if (!execute(broker, journal, account, SignalAction::SELL, 0.01, 49500.0, "entry-short"))
            return 12;
        if (!near(journal.positionQty(), -0.01)) return 13;
        position = account.positions().get("BTCUSDT");
        if (position == nullptr || !near(position->quantity, -0.01)) return 14;
    }
    std::remove(journalPath);
    return 0;
}

int testDowntrendToRangeWaitsForFlat() {
    const char* journalPath = "test_strategy_handoff_range.csv";
    std::remove(journalPath);
    {
        account::AccountManager account(10000.0);
        Execution journal(journalPath);
        execution::PaperBroker broker;
        market::StrategyHandoffController handoff(market::Regime::Downtrend);

        if (!execute(broker, journal, account, SignalAction::SELL, 0.01, 50000.0, "entry-short"))
            return 1;

        handoff.request(market::Regime::Range);
        market::HandoffContext context;
        context.positionFlat = false;
        context.existingPositionProtected = true;
        context.openOrdersReconciled = true;
        auto permission = handoff.evaluate(context);
        if (permission.canOpenNewPosition ||
            permission.status != market::HandoffStatus::WaitingForFlatPosition ||
            permission.pendingStrategy != market::StrategyId::Range) return 2;

        if (!execute(broker, journal, account, SignalAction::BUY, 0.01, 50500.0, "exit-short"))
            return 3;
        if (!near(journal.positionQty(), 0.0)) return 4;

        context.positionFlat = true;
        permission = handoff.evaluate(context);
        if (permission.status != market::HandoffStatus::Activated ||
            permission.activeStrategy != market::StrategyId::Range ||
            !permission.canOpenNewPosition) return 5;
    }
    std::remove(journalPath);
    return 0;
}
}

int main() {
    if (const int result = testTrendToDowntrendWaitsForFlat()) {
        std::cerr << "trend-to-downtrend execution handoff failed: " << result << '\n';
        return 10 + result;
    }
    if (const int result = testDowntrendToRangeWaitsForFlat()) {
        std::cerr << "downtrend-to-range execution handoff failed: " << result << '\n';
        return 30 + result;
    }
    std::cout << "strategy handoff execution integration tests passed\n";
    return 0;
}
