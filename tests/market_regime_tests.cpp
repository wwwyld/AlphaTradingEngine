#include "market/RegimeStateMachine.h"
#include "market/StrategyHandoff.h"

#include <iostream>

namespace {

market::RegimeScores scores(market::Regime regime, double confidence,
                            market::Regime secondary = market::Regime::Unknown,
                            double secondaryConfidence = 0.0) {
    market::RegimeScores result;
    for (auto known : market::kKnownRegimes) {
        if (known == regime) result.values[static_cast<std::size_t>(known) - 1] = confidence;
        if (known == secondary) result.values[static_cast<std::size_t>(known) - 1] = secondaryConfidence;
    }
    return result;
}

int testInitialConfirmationAndCooldown() {
    market::RegimeStateMachine machine;
    auto first = machine.update(scores(market::Regime::Accumulation, 0.80), 1000);
    if (!first.accepted || first.changed || machine.current() != market::Regime::Unknown) return 1;

    auto second = machine.update(scores(market::Regime::Accumulation, 0.82), 2000);
    if (!second.changed || machine.current() != market::Regime::Accumulation) return 2;
    if (machine.cooldownRemaining() != 2) return 3;

    auto cooldown1 = machine.update(scores(market::Regime::MarkupInitiation, 0.95), 3000);
    if (cooldown1.changed || cooldown1.reason != "cooldown_active") return 4;
    auto cooldown2 = machine.update(scores(market::Regime::MarkupInitiation, 0.95), 4000);
    if (cooldown2.changed || machine.current() != market::Regime::Accumulation) return 5;

    auto candidate = machine.update(scores(market::Regime::MarkupInitiation, 0.90), 5000);
    if (candidate.changed || candidate.candidate != market::Regime::MarkupInitiation) return 6;
    auto confirmed = machine.update(scores(market::Regime::MarkupInitiation, 0.92), 6000);
    if (!confirmed.changed || machine.current() != market::Regime::MarkupInitiation) return 7;
    return 0;
}

int testHysteresisAndInvalidInput() {
    market::RegimeStateMachineConfig config;
    config.cooldownBars = 0;
    market::RegimeStateMachine machine(config);
    machine.update(scores(market::Regime::Markup, 0.90), 1000);
    machine.update(scores(market::Regime::Markup, 0.91), 2000);

    auto weakChallenge = machine.update(
        scores(market::Regime::Distribution, 0.75, market::Regime::Markup, 0.70), 3000);
    if (weakChallenge.changed || machine.current() != market::Regime::Markup) return 1;

    auto invalid = scores(market::Regime::Markdown, 0.90);
    invalid.values[0] = 1.5;
    auto rejected = machine.update(invalid, 4000);
    if (rejected.accepted || rejected.reason != "invalid_regime_scores") return 2;

    auto forming = machine.update(scores(market::Regime::Markdown, 0.95), 4000, false);
    if (forming.accepted || forming.reason != "forming_candle_ignored") return 3;

    auto stale = machine.update(scores(market::Regime::Markdown, 0.95), 2000);
    if (stale.accepted || stale.reason != "stale_or_out_of_order_candle") return 4;
    return 0;
}

int testUnknownWhenConfidenceCollapses() {
    market::RegimeStateMachineConfig config;
    config.cooldownBars = 0;
    market::RegimeStateMachine machine(config);
    machine.update(scores(market::Regime::Markdown, 0.85), 1000);
    machine.update(scores(market::Regime::Markdown, 0.86), 2000);

    market::RegimeScores noConfidence;
    auto pending = machine.update(noConfidence, 3000);
    if (pending.changed || pending.candidate != market::Regime::Unknown) return 1;
    auto cleared = machine.update(noConfidence, 4000);
    if (!cleared.changed || machine.current() != market::Regime::Unknown) return 2;
    return 0;
}

int testSafeStrategyHandoff() {
    market::StrategyHandoffController handoff(market::Regime::Markup);
    auto stable = handoff.evaluate({});
    if (!stable.canOpenNewPosition || stable.activeStrategy != market::StrategyId::TrendLong) return 1;

    handoff.request(market::Regime::Markdown);
    market::HandoffContext context;
    context.existingPositionProtected = false;
    auto draining = handoff.evaluate(context);
    if (draining.canOpenNewPosition ||
        draining.status != market::HandoffStatus::DrainingOldStrategy ||
        !draining.canManageExistingPosition) return 2;

    context.existingPositionProtected = true;
    auto waitingOrders = handoff.evaluate(context);
    if (waitingOrders.status != market::HandoffStatus::WaitingForOrderReconciliation) return 3;

    context.openOrdersReconciled = true;
    context.positionFlat = false;
    auto waitingFlat = handoff.evaluate(context);
    if (waitingFlat.status != market::HandoffStatus::WaitingForFlatPosition) return 4;

    context.positionFlat = true;
    auto activated = handoff.evaluate(context);
    if (activated.status != market::HandoffStatus::Activated ||
        activated.activeStrategy != market::StrategyId::TrendShort ||
        !activated.canOpenNewPosition) return 5;
    return 0;
}

int testRiskHaltBlocksActivation() {
    market::StrategyHandoffController handoff(market::Regime::Markup);
    handoff.request(market::Regime::Markdown);
    market::HandoffContext context;
    context.riskHalted = true;
    context.openOrdersReconciled = true;
    context.positionFlat = true;
    context.existingPositionProtected = true;

    auto blocked = handoff.evaluate(context);
    if (blocked.status != market::HandoffStatus::BlockedByRisk ||
        blocked.canOpenNewPosition ||
        handoff.activeStrategy() != market::StrategyId::TrendLong) return 1;

    context.riskHalted = false;
    auto activated = handoff.evaluate(context);
    if (activated.status != market::HandoffStatus::Activated) return 2;
    return 0;
}

} // namespace

int main() {
    if (const int rc = testInitialConfirmationAndCooldown(); rc != 0) {
        std::cerr << "testInitialConfirmationAndCooldown failed: " << rc << "\n";
        return 10 + rc;
    }
    if (const int rc = testHysteresisAndInvalidInput(); rc != 0) {
        std::cerr << "testHysteresisAndInvalidInput failed: " << rc << "\n";
        return 20 + rc;
    }
    if (const int rc = testUnknownWhenConfidenceCollapses(); rc != 0) {
        std::cerr << "testUnknownWhenConfidenceCollapses failed: " << rc << "\n";
        return 30 + rc;
    }
    if (const int rc = testSafeStrategyHandoff(); rc != 0) {
        std::cerr << "testSafeStrategyHandoff failed: " << rc << "\n";
        return 40 + rc;
    }
    if (const int rc = testRiskHaltBlocksActivation(); rc != 0) {
        std::cerr << "testRiskHaltBlocksActivation failed: " << rc << "\n";
        return 50 + rc;
    }
    std::cout << "market regime tests passed\n";
    return 0;
}
