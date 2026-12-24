#include "research/AdaptiveMemoryTransitionModel.h"
#include "research/SignalAdapter.h"

#include <cmath>
#include <iostream>
#include <vector>

using namespace research;

int main() {
    std::vector<TransitionSample> samples;
    samples.reserve(500);
    // Deterministic synthetic process: next state usually persists, but
    // a one-step reversal is more likely after a RANGE state.
    std::vector<RecursiveRegime> history(12, RecursiveRegime::Up);
    for (int i = 0; i < 500; ++i) {
        const auto current = history[0];
        RecursiveRegime next = current;
        if (i % 17 == 0) next = RecursiveRegime::Range;
        else if (current == RecursiveRegime::Range && i % 3 == 0) next = RecursiveRegime::Down;
        TransitionSample sample;
        sample.decisionTimeMs = static_cast<std::int64_t>(i) * 4LL * 60LL * 60LL * 1000LL;
        sample.labelAvailableAtMs = sample.decisionTimeMs + 24LL * 60LL * 60LL * 1000LL;
        sample.history = history;
        sample.slowState = (i % 80 < 40) ? RecursiveRegime::Up : RecursiveRegime::Range;
        sample.volatilityBucket = i % 2;
        sample.nextState = next;
        samples.push_back(sample);
        for (std::size_t j = history.size() - 1; j > 0; --j) history[j] = history[j - 1];
        history[0] = next;
    }

    AdaptiveMemoryConfig cfg;
    cfg.minContextSupport = 5;
    AdaptiveMemoryTransitionModel model(cfg);
    const std::int64_t cutoff = samples.back().labelAvailableAtMs;
    if (!model.fit(samples, cutoff) || !model.isFitted() || model.selectedDepth() == 0) return 1;

    const auto prediction = model.predict(history, RecursiveRegime::Up, 0);
    if (!prediction.valid) return 2;
    double sum = 0.0;
    for (double p : prediction.probability) {
        if (!std::isfinite(p) || p <= 0.0 || p >= 1.0) return 3;
        sum += p;
    }
    if (std::abs(sum - 1.0) > 1e-9) return 4;

    OverlayConfig overlayCfg;
    overlayCfg.enabled = true;
    overlayCfg.adverseVetoProbability = 0.60;
    overlayCfg.adverseReduceProbability = 0.40;
    overlayCfg.reducedRiskMultiplier = 0.5;
    RecursiveStateSignalOverlay overlay(overlayCfg);

    TransitionPrediction adverse;
    adverse.valid = true;
    adverse.probability = {{0.10, 0.75, 0.15}};
    const auto veto = overlay.apply({CandidateSide::Long, 1.0}, adverse);
    if (veto.allow || veto.riskMultiplier != 0.0) return 5;

    TransitionPrediction uncertain;
    uncertain.valid = false;
    const auto pass = overlay.apply({CandidateSide::Short, 1.0}, uncertain);
    if (!pass.allow || pass.riskMultiplier != 1.0) return 6;

    const auto reduced = overlay.apply({CandidateSide::Long, 1.0}, TransitionPrediction{
        {{0.45, 0.45, 0.10}}, 2, 2, 50, 0.9, 0.1, true});
    if (!reduced.allow || reduced.riskMultiplier != 0.5) return 7;

    risk::PositionSizingConfig sizing;
    sizing.riskFraction = 0.01;
    sizing.maxLeverage = 1.0;
    sizing.quantityStep = 0.001;
    sizing.minQuantity = 0.001;
    sizing.takerFeeRate = 0.0005;
    sizing.slippageBps = 2.0;
    const research::BacktestSignal shortCandidate{
        research::TradeSide::Short, 105.0, 90.0, true};
    const auto baseSized = research::makeRiskManagedSignal(
        "BTCUSDT", shortCandidate, 100.0, 10000.0, sizing);
    const auto overlaySized = research::makeRecursiveRiskManagedSignal(
        "BTCUSDT", shortCandidate,
        TransitionPrediction{{0.50, 0.40, 0.10}, 2, 2, 50, 0.9, 0.1, true},
        overlay, 100.0, 10000.0, sizing);
    if (!baseSized || !overlaySized || overlaySized->qty >= baseSized->qty) return 8;

    std::cout << "adaptive recursive state tests passed; selected depth="
              << model.selectedDepth() << "\n";
    return 0;
}
