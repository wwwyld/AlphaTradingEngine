#include "market/AdaptiveStrategyRouter.h"
#include "core/PositionSizer.h"
#include "market/RegimeClassifier.h"
#include <cmath>
#include <iostream>

namespace {
market::RegimeFeatures matrixFeatures(double atr, double efficiency, double slope) {
    market::RegimeFeatures f;
    f.valid = true; f.atrPercent = atr; f.rangeEfficiency = efficiency;
    f.emaLongSlope = slope; f.emaFast = 101.0; f.emaSlow = 100.0;
    return f;
}
market::RegimeScores scores(market::Regime regime, double confidence) {
    market::RegimeScores s;
    for (std::size_t i = 0; i < market::kKnownRegimes.size(); ++i)
        if (market::kKnownRegimes[i] == regime) s.values[i] = confidence;
    return s;
}
market::KlineSeries synthetic(bool up, bool range) {
    market::KlineSeries s;
    s.symbol = "BTCUSDT"; s.interval = "1h";
    double p = 50000.0;
    for (int i = 0; i < 260; ++i) {
        const double previous = p;
        if (range) p = 50000.0 + 150.0 * std::sin(static_cast<double>(i) * 0.3141592653589793);
        else p += up ? 12.0 : -12.0;
        market::Candle c;
        c.openTimeMs = static_cast<std::int64_t>(i) * 3600000;
        c.closeTimeMs = c.openTimeMs + 3599999;
        c.open = previous; c.close = p;
        c.high = std::max(previous, p) + 5.0;
        c.low = std::min(previous, p) - 5.0;
        c.volume = 10.0;
        s.candles.push_back(c);
    }
    return s;
}
int testThreeRegimeClassifier() {
    market::RegimeClassifier classifier;
    const auto up = classifier.score(classifier.extract(synthetic(true, false)));
    const auto down = classifier.score(classifier.extract(synthetic(false, false)));
    const auto range = classifier.score(classifier.extract(synthetic(false, true)));
    if (up.strongest() != market::Regime::Uptrend) return 1;
    if (down.strongest() != market::Regime::Downtrend) return 2;
    if (range.strongest() != market::Regime::Range) return 3;
    return 0;
}
int testStateMachineTransitions() {
    market::RegimeStateMachineConfig cfg; cfg.cooldownBars = 0;
    market::RegimeStateMachine machine(cfg);
    machine.update(scores(market::Regime::Uptrend, 0.85), 1000);
    auto first = machine.update(scores(market::Regime::Uptrend, 0.86), 2000);
    if (!first.changed || machine.current() != market::Regime::Uptrend) return 1;
    machine.update(scores(market::Regime::Downtrend, 0.90), 3000);
    auto switched = machine.update(scores(market::Regime::Downtrend, 0.92), 4000);
    if (!switched.changed || machine.current() != market::Regime::Downtrend) return 2;
    machine.update(scores(market::Regime::Range, 0.90), 5000);
    switched = machine.update(scores(market::Regime::Range, 0.92), 6000);
    if (!switched.changed || machine.current() != market::Regime::Range) return 3;
    return 0;
}
int testHandoffAndRiskHalt() {
    market::StrategyHandoffController h(market::Regime::Uptrend);
    if (h.evaluate({}).activeStrategy != market::StrategyId::TrendLong) return 1;
    h.request(market::Regime::Downtrend);
    market::HandoffContext c;
    c.positionFlat = false;
    auto p = h.evaluate(c);
    if (p.canOpenNewPosition || p.status != market::HandoffStatus::DrainingOldStrategy) return 2;
    c.existingPositionProtected = true; c.openOrdersReconciled = true; c.positionFlat = false;
    p = h.evaluate(c);
    if (p.status != market::HandoffStatus::WaitingForFlatPosition) return 3;
    c.positionFlat = true; c.riskHalted = true;
    p = h.evaluate(c);
    if (p.status != market::HandoffStatus::BlockedByRisk) return 4;
    c.riskHalted = false;
    p = h.evaluate(c);
    if (p.status != market::HandoffStatus::Activated ||
        p.activeStrategy != market::StrategyId::TrendShort) return 5;
    h.request(market::Regime::Unknown);
    c.existingPositionProtected = true; c.openOrdersReconciled = true; c.positionFlat = true;
    p = h.evaluate(c);
    if (p.status != market::HandoffStatus::Activated ||
        p.activeStrategy != market::StrategyId::None || p.canOpenNewPosition) return 6;
    return 0;
}
int testRouterAutomaticallyRequestsHandoff() {
    market::AdaptiveStrategyRouter router;
    router.updateRegime(scores(market::Regime::Uptrend, 0.85), 1000);
    auto changed = router.updateRegime(scores(market::Regime::Uptrend, 0.86), 2000);
    if (!changed.changed ||
        router.handoff().pendingStrategy() != market::StrategyId::TrendLong) return 1;
    market::MarketSentiment neutral{50.0, 2000, true};
    router.updateFeatures(matrixFeatures(0.004, 0.60, 0.002));
    market::HandoffContext context;
    context.openOrdersReconciled = true;
    auto decision = router.evaluate(neutral, 2000, context);
    if (!decision.newEntriesAllowed || decision.strategy != market::StrategyId::TrendLong ||
        decision.transitionPending) return 2;
    return 0;
}
int testExtremeFearDoesNotCreateCountertrendLong() {
    market::RegimeStateMachineConfig config;
    config.cooldownBars = 0;
    market::AdaptiveStrategyRouter router(config);
    router.updateRegime(scores(market::Regime::Downtrend, 0.85), 1000);
    auto changed = router.updateRegime(scores(market::Regime::Downtrend, 0.86), 2000);
    if (!changed.changed || router.stateMachine().current() != market::Regime::Downtrend) return 1;

    market::MarketSentiment extremeFear{15.0, 2000, true};
    router.updateFeatures(matrixFeatures(0.004, 0.60, 0.002));
    market::HandoffContext context;
    context.openOrdersReconciled = true;
    const auto decision = router.evaluate(extremeFear, 2000, context);
    if (decision.regime != market::Regime::Downtrend ||
        decision.strategy != market::StrategyId::TrendShort ||
        decision.sentiment.riskMultiplier != 0.65) return 2;

    auto firstReversalBar = router.updateRegime(scores(market::Regime::Uptrend, 0.90), 3000);
    if (firstReversalBar.changed ||
        router.stateMachine().current() != market::Regime::Downtrend) return 3;
    auto confirmedReversal = router.updateRegime(scores(market::Regime::Uptrend, 0.92), 4000);
    if (!confirmedReversal.changed ||
        router.stateMachine().current() != market::Regime::Uptrend) return 4;
    if (router.handoff().pendingStrategy() != market::StrategyId::TrendLong) return 5;
    return 0;
}
int testSentimentRiskMultiplierChangesPositionRisk() {
    risk::PositionSizingConfig base;
    base.quantityStep = 0.001;
    base.minQuantity = 0.001;
    const auto normal = risk::calculatePositionSize(10000.0, 50000.0, 49000.0, true, base);
    base.riskMultiplier = 0.65;
    const auto reduced = risk::calculatePositionSize(10000.0, 50000.0, 49000.0, true, base);
    if (!normal.approved || !reduced.approved) return 1;
    if (std::abs(normal.riskBudget - 100.0) > 1e-9 ||
        std::abs(reduced.riskBudget - 65.0) > 1e-9) return 2;
    if (!(reduced.quantity < normal.quantity)) return 3;
    base.riskMultiplier = 1.01;
    if (risk::calculatePositionSize(10000.0, 50000.0, 49000.0, true, base).approved) return 4;
    return 0;
}
int testSentimentFreshnessAndBands() {
    market::MarketSentiment s{15.0, 1000, true};
    auto a = market::assessSentiment(s, 2000);
    if (!a.valid || a.band != market::SentimentBand::ExtremeFear ||
        std::abs(a.riskMultiplier - 0.65) > 1e-9) return 1;
    s.value = 85.0;
    a = market::assessSentiment(s, 2000);
    if (!a.valid || a.band != market::SentimentBand::ExtremeGreed) return 2;
    a = market::assessSentiment(s, 1000 + 40LL * 60 * 60 * 1000);
    if (a.valid || a.band != market::SentimentBand::Unavailable) return 3;
    return 0;
}

int testMultidimensionalDecisionMatrix() {
    market::MarketDecisionMatrix matrix;
    const market::SentimentAssessment neutral{};
    const auto strongTrendHighVol = matrix.evaluate(
        market::Regime::Uptrend, matrixFeatures(0.010, 0.70, 0.004), neutral);
    if (!strongTrendHighVol.allowEntry ||
        strongTrendHighVol.setup != market::MatrixSetup::TrendBreakout ||
        strongTrendHighVol.volatility != market::VolatilityBand::High ||
        strongTrendHighVol.trendStrength != market::TrendStrength::Strong ||
        std::abs(strongTrendHighVol.riskMultiplier - 0.65) > 1e-9) return 1;
    const auto weakTrendHighVol = matrix.evaluate(
        market::Regime::Downtrend, matrixFeatures(0.010, 0.10, 0.0002), neutral);
    if (weakTrendHighVol.allowEntry ||
        weakTrendHighVol.setup != market::MatrixSetup::NoTrade) return 2;
    const auto rangeNormalVol = matrix.evaluate(
        market::Regime::Range, matrixFeatures(0.004, 0.15, 0.0002), neutral);
    if (!rangeNormalVol.allowEntry ||
        rangeNormalVol.setup != market::MatrixSetup::RangeMeanReversion ||
        std::abs(rangeNormalVol.riskMultiplier - 1.0) > 1e-9) return 3;
    const auto rangeHighVol = matrix.evaluate(
        market::Regime::Range, matrixFeatures(0.010, 0.15, 0.0002), neutral);
    if (rangeHighVol.allowEntry) return 4;
    market::SentimentAssessment fear;
    fear.valid = true; fear.band = market::SentimentBand::ExtremeFear;
    fear.riskMultiplier = 0.65;
    const auto fearInDowntrend = matrix.evaluate(
        market::Regime::Downtrend, matrixFeatures(0.004, 0.40, 0.002), fear);
    if (!fearInDowntrend.allowEntry ||
        fearInDowntrend.regime != market::Regime::Downtrend ||
        std::abs(fearInDowntrend.riskMultiplier - 0.5525) > 1e-9) return 5;
    const auto unknown = matrix.evaluate(
        market::Regime::Unknown, matrixFeatures(0.004, 0.60, 0.002), neutral);
    if (unknown.allowEntry) return 6;
    return 0;
}

int testRegimeScoringUsesConfiguredThresholds() {
    market::RegimeFeatures f;
    f.valid = true;
    f.emaFast = 100.3;
    f.emaSlow = 100.0;
    f.emaLong = 100.0;
    f.emaLongSlope = 0.002;
    f.rangeEfficiency = 0.10;
    f.structureDirection = 1.0;

    market::RegimeClassifierConfig permissiveRange;
    permissiveRange.trendSlopeThreshold = 0.010;
    permissiveRange.trendSeparationThreshold = 0.010;
    permissiveRange.rangeEfficiencyMax = 0.25;
    const auto range = market::RegimeClassifier(permissiveRange).score(f);
    if (range.strongest() != market::Regime::Range) return 1;

    market::RegimeClassifierConfig sensitiveTrend = permissiveRange;
    sensitiveTrend.trendSlopeThreshold = 0.001;
    sensitiveTrend.trendSeparationThreshold = 0.001;
    const auto trend = market::RegimeClassifier(sensitiveTrend).score(f);
    if (trend.strongest() != market::Regime::Uptrend) return 2;

    sensitiveTrend.trendSlopeThreshold = 0.0;
    if (market::RegimeClassifier(sensitiveTrend).score(f).strongest() !=
        market::Regime::Unknown) return 3;
    return 0;
}

}
int main() {
    if (int r = testThreeRegimeClassifier()) { std::cerr << "classifier " << r << "\n"; return 10+r; }
    if (int r = testStateMachineTransitions()) { std::cerr << "state machine " << r << "\n"; return 20+r; }
    if (int r = testHandoffAndRiskHalt()) { std::cerr << "handoff " << r << "\n"; return 30+r; }
    if (int r = testRouterAutomaticallyRequestsHandoff()) { std::cerr << "router " << r << "\n"; return 35+r; }
    if (int r = testExtremeFearDoesNotCreateCountertrendLong()) { std::cerr << "extreme fear " << r << "\n"; return 38+r; }
    if (int r = testSentimentRiskMultiplierChangesPositionRisk()) { std::cerr << "sentiment sizing " << r << "\\n"; return 39+r; }
    if (int r = testSentimentFreshnessAndBands()) { std::cerr << "sentiment " << r << "\n"; return 40+r; }
    if (int r = testMultidimensionalDecisionMatrix()) { std::cerr << "decision matrix " << r << "\n"; return 50+r; }
    if (int r = testRegimeScoringUsesConfiguredThresholds()) { std::cerr << "configured regime thresholds " << r << "\n"; return 60+r; }
    std::cout << "three-regime adaptive routing tests passed\n";
    return 0;
}
