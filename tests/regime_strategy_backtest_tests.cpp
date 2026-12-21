#include "research/RegimeStrategyBacktest.h"

#include <algorithm>

#include <cmath>
#include <iostream>
#include <utility>
#include <vector>

namespace {
market::KlineSeries makeSeries(const std::string& interval, std::int64_t stepMs,
                               std::size_t count) {
    market::KlineSeries series{"BTCUSDT", interval, {}};
    double price = 100.0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto openTime = static_cast<std::int64_t>(i) * stepMs;
        const double open = price;
        price += 0.2;
        const double close = price;
        series.candles.push_back({openTime, openTime + stepMs - 1,
                                  open, close + 0.1, open - 0.1, close, 10.0});
    }
    return series;
}
}

int main() {
    const auto m15 = makeSeries("15m", 15LL * 60 * 1000, 160);
    const auto h1 = makeSeries("1h", 60LL * 60 * 1000, 40);
    const auto h4 = makeSeries("4h", 4LL * 60 * 60 * 1000, 10);

    research::RegimeStrategyBacktestConfig config;
    if (config.trend.rewardRisk != 2.5) {
        std::cerr << "default trend reward/risk must match the 2.5 system target\\n";
        return 5;
    }
    config.classifier.fastPeriod = 2;
    config.classifier.slowPeriod = 3;
    config.classifier.longPeriod = 4;
    config.classifier.atrPeriod = 2;
    config.classifier.structureLookback = 4;
    config.stateMachine.enterConfidence = 0.50;
    config.stateMachine.exitConfidence = 0.30;
    config.stateMachine.minAdvantage = 0.05;
    config.stateMachine.confirmBars = 1;
    config.stateMachine.cooldownBars = 0;

    // Indexed classifier access must exactly match an independently copied
    // closed-candle prefix, while avoiding that copy in the production replay.
    market::RegimeClassifier indexedClassifier(config.classifier);
    const auto cachedH1 = indexedClassifier.prepare(h1);
    const auto cachedH4 = indexedClassifier.prepare(h4);
    if (!cachedH1.matches(h1.candles.size()) ||
        !cachedH4.matches(h4.candles.size())) {
        std::cerr << "regime EMA cache preparation failed\n";
        return 9;
    }
    for (const std::size_t h1Last : {std::size_t{5}, std::size_t{20}, h1.candles.size() - 1}) {
        market::KlineSeries prefix1{"BTCUSDT", "1h", {}};
        market::KlineSeries prefix4{"BTCUSDT", "4h", {}};
        prefix1.candles.assign(h1.candles.begin(), h1.candles.begin() + h1Last + 1);
        const std::size_t h4Last = std::min(h4.candles.size() - 1, h1Last / 4);
        prefix4.candles.assign(h4.candles.begin(), h4.candles.begin() + h4Last + 1);
        const auto indexedFeatures = indexedClassifier.extractAt(h1, h1Last);
        const auto copiedFeatures = indexedClassifier.extract(prefix1);
        const auto cachedFeatures = indexedClassifier.extractAt(h1, h1Last, &cachedH1);
        if (cachedFeatures.valid != indexedFeatures.valid ||
            std::abs(cachedFeatures.emaFast - indexedFeatures.emaFast) > 1e-12 ||
            std::abs(cachedFeatures.emaSlow - indexedFeatures.emaSlow) > 1e-12 ||
            std::abs(cachedFeatures.emaLong - indexedFeatures.emaLong) > 1e-12 ||
            std::abs(cachedFeatures.emaLongSlope - indexedFeatures.emaLongSlope) > 1e-12) {
            std::cerr << "cached EMA features differ from indexed EMA features\n";
            return 10;
        }
        if (indexedFeatures.valid != copiedFeatures.valid ||
            std::abs(indexedFeatures.emaFast - copiedFeatures.emaFast) > 1e-12 ||
            std::abs(indexedFeatures.emaLongSlope - copiedFeatures.emaLongSlope) > 1e-12) {
            std::cerr << "indexed feature extraction differs from copied prefix\n";
            return 7;
        }
        const auto indexedScores = indexedClassifier.scoreAt(
            h1, h1Last, h4, h4Last);
        const auto copiedScores = indexedClassifier.score(prefix1, prefix4);
        const auto cachedScores = indexedClassifier.scoreAt(
            h1, h1Last, h4, h4Last, &cachedH1, &cachedH4);
        for (std::size_t j = 0; j < cachedScores.values.size(); ++j) {
            if (std::abs(cachedScores.values[j] - indexedScores.values[j]) > 1e-12) {
                std::cerr << "cached regime scores differ from indexed scores\n";
                return 11;
            }
        }
        for (std::size_t j = 0; j < indexedScores.values.size(); ++j) {
            if (std::abs(indexedScores.values[j] - copiedScores.values[j]) > 1e-12) {
                std::cerr << "indexed regime scores differ from copied prefixes\n";
                return 8;
            }
        }
    }

    const auto result = research::RegimeStrategyBacktest{}.run(m15, h1, h4, {}, config);
    if (!result.valid || result.regimes.size() != m15.candles.size() ||
        result.unknownBars == m15.candles.size() || !result.portfolio.valid) {
        std::cerr << "historical regime strategy replay failed: " << result.error << "\n";
        return 1;
    }

    if (result.transitionEvents.empty()) {
        std::cerr << "transition diagnostic events must be populated\\n";
        return 14;
    }
    for (const auto& event : result.transitionEvents) {
        const auto h1Features = indexedClassifier.extractAt(
            h1, event.h1Bar, &cachedH1);
        std::size_t h4Last = 0;
        while (h4Last + 1 < h4.candles.size() &&
               h4.candles[h4Last + 1].closeTimeMs <= event.closeTimeMs)
            ++h4Last;
        const auto h4Features = indexedClassifier.extractAt(
            h4, h4Last, &cachedH4);
        const auto adjusted = indexedClassifier.scoreAt(
            h1, event.h1Bar, h4, h4Last, &cachedH1, &cachedH4);
        const auto rawH1 = indexedClassifier.score(h1Features);
        const auto rawH4 = indexedClassifier.score(h4Features);
        if (std::abs(event.uptrendScore - adjusted.score(market::Regime::Uptrend)) > 1e-12 ||
            std::abs(event.downtrendScore - adjusted.score(market::Regime::Downtrend)) > 1e-12 ||
            std::abs(event.rangeScore - adjusted.score(market::Regime::Range)) > 1e-12 ||
            std::abs(event.h1UptrendScore - rawH1.score(market::Regime::Uptrend)) > 1e-12 ||
            std::abs(event.h1DowntrendScore - rawH1.score(market::Regime::Downtrend)) > 1e-12 ||
            std::abs(event.h1RangeScore - rawH1.score(market::Regime::Range)) > 1e-12 ||
            std::abs(event.h4UptrendScore - rawH4.score(market::Regime::Uptrend)) > 1e-12 ||
            std::abs(event.h4DowntrendScore - rawH4.score(market::Regime::Downtrend)) > 1e-12 ||
            std::abs(event.h4RangeScore - rawH4.score(market::Regime::Range)) > 1e-12 ||
            event.h4Context != rawH4.strongest() ||
            std::abs(event.emaLongSlope - h1Features.emaLongSlope) > 1e-12 ||
            std::abs(event.rangeEfficiency - h1Features.rangeEfficiency) > 1e-12) {
            std::cerr << "transition diagnostic snapshot differs from closed-candle classifier inputs\\n";
            return 15;
        }
    }

    // Entry-mode tournament variants must preserve the exact regime stream.
    // Only the trend signal generator changes; the matrix allowEntry/risk gates remain.
    for (const auto mode : {research::TrendEntryMode::PullbackOnly,
                            research::TrendEntryMode::BreakoutOnly,
                            research::TrendEntryMode::Combined,
                            research::TrendEntryMode::ConfirmedBreakoutPullback}) {
        auto variantConfig = config;
        variantConfig.signalsOnly = true;
        variantConfig.forceTrendEntryModeOverride = true;
        variantConfig.trend.entryMode = mode;
        const auto variant = research::RegimeStrategyBacktest{}.run(
            m15, h1, h4, {}, variantConfig);
        if (!variant.valid || variant.regimes != result.regimes ||
            variant.trendSignals.size() != result.trendSignals.size()) {
            std::cerr << "entry-mode override changed regimes or failed signal generation\\n";
            return 16;
        }
    }

    // Direction-specific entry-mode overrides preserve the same causal regimes
    // and leave both long and short directions eligible.
    for (const auto modes : {
             std::pair{research::TrendEntryMode::PullbackOnly,
                       research::TrendEntryMode::BreakoutOnly},
             std::pair{research::TrendEntryMode::BreakoutOnly,
                       research::TrendEntryMode::PullbackOnly}}) {
        auto variantConfig = config;
        variantConfig.signalsOnly = true;
        variantConfig.forceTrendEntryModeByDirection = true;
        variantConfig.longTrendEntryMode = modes.first;
        variantConfig.shortTrendEntryMode = modes.second;
        const auto variant = research::RegimeStrategyBacktest{}.run(
            m15, h1, h4, {}, variantConfig);
        if (!variant.valid || variant.regimes != result.regimes ||
            variant.trendSignals.size() != result.trendSignals.size()) {
            std::cerr << "direction-specific entry override changed regimes or failed\\n";
            return 17;
        }
    }

    // Strict short-only mode must suppress all Uptrend/Range entries and
    // must never leave a Long signal eligible, even if the matrix selects one.
    auto shortOnlyConfig = config;
    shortOnlyConfig.shortOnly = true;
    shortOnlyConfig.signalsOnly = true;
    const auto shortOnly = research::RegimeStrategyBacktest{}.run(
        m15, h1, h4, {}, shortOnlyConfig);
    if (!shortOnly.valid || shortOnly.regimes != result.regimes ||
        shortOnly.trendSignals.size() != result.trendSignals.size()) {
        std::cerr << "short-only ablation failed or changed causal regime decisions\\n";
        return 18;
    }
    for (std::size_t i = 0; i < shortOnly.trendSignals.size(); ++i) {
        const auto& signal = shortOnly.trendSignals[i];
        if (signal.valid &&
            (shortOnly.regimes[i] != market::Regime::Downtrend ||
             signal.side != research::TradeSide::Short)) {
            std::cerr << "short-only mode retained a non-short/downtrend signal\\n";
            return 19;
        }
    }

    auto baselineConfig = config;
    baselineConfig.useDecisionMatrix = false;
    const auto baseline = research::RegimeStrategyBacktest{}.run(
        m15, h1, h4, {}, baselineConfig);
    if (!baseline.valid || baseline.regimes != result.regimes) {
        std::cerr << "matrix-disabled baseline must use identical regime decisions\n";
        return 6;
    }

    // Mutating only future candles must not change decisions already made.
    auto changedH1 = h1;
    auto changedH4 = h4;
    changedH1.candles.back().close += 1000.0;
    changedH1.candles.back().high += 1000.0;
    changedH4.candles.back().close += 2000.0;
    changedH4.candles.back().high += 2000.0;
    const auto changed = research::RegimeStrategyBacktest{}.run(
        m15, changedH1, changedH4, {}, config);
    if (!changed.valid || changed.regimes.size() != result.regimes.size()) {
        std::cerr << "future mutation replay failed\n";
        return 2;
    }
    const std::size_t cutoff = 100;
    for (std::size_t i = 0; i < cutoff; ++i) {
        if (result.regimes[i] != changed.regimes[i]) {
            std::cerr << "future candle leaked into an earlier regime decision at bar "
                      << i << "\n";
            return 3;
        }
    }

    // A daily sentiment observation timestamped after the replay horizon
    // must not affect any earlier 15m decision or portfolio result.
    auto futureSentimentConfig = config;
    futureSentimentConfig.sentimentSeries.push_back(
        market::MarketSentiment{0.0, m15.candles.back().closeTimeMs + 86400000LL, true});
    const auto futureSentiment = research::RegimeStrategyBacktest{}.run(
        m15, h1, h4, {}, futureSentimentConfig);
    if (!futureSentiment.valid ||
        std::abs(futureSentiment.portfolio.finalEquity - result.portfolio.finalEquity) > 1e-9) {
        std::cerr << "future sentiment observation leaked into historical replay\\n";
        return 12;
    }
    auto unorderedSentimentConfig = config;
    unorderedSentimentConfig.sentimentSeries = {
        market::MarketSentiment{50.0, 2000, true},
        market::MarketSentiment{50.0, 1000, true}};
    const auto unorderedSentiment = research::RegimeStrategyBacktest{}.run(
        m15, h1, h4, {}, unorderedSentimentConfig);
    if (unorderedSentiment.valid ||
        unorderedSentiment.error != "sentiment_series_timestamps_not_strictly_increasing") {
        std::cerr << "unordered sentiment timestamps must be rejected\\n";
        return 13;
    }

    auto mismatched = h1;
    mismatched.symbol = "ETHUSDT";
    const auto rejected = research::RegimeStrategyBacktest{}.run(
        m15, mismatched, h4, {}, config);
    if (rejected.valid || rejected.error != "invalid_or_mismatched_market_series") {
        std::cerr << "mismatched symbols must be rejected\n";
        return 4;
    }

    std::cout << "historical regime strategy replay tests passed\n";
    return 0;
}
