#pragma once

#include "market/MarketDecisionMatrix.h"
#include "market/RegimeClassifier.h"
#include "market/RegimeStateMachine.h"
#include "research/RangeMeanReversionStrategy.h"
#include "research/RegimePortfolioBacktest.h"
#include "research/TrendPullbackBreakoutStrategy.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace research {

struct RegimeStrategyBacktestConfig {
    market::RegimeClassifierConfig classifier;
    market::RegimeStateMachineConfig stateMachine;
    market::DecisionMatrixConfig decisionMatrix;
    bool useDecisionMatrix = true;
    // Research-only ablation: require a pullback and a close beyond the prior swing range.
    // Disabled by default so the established matrix behavior remains unchanged.
    bool requireBreakoutConfirmationForPullback = false;
    // Research-only ablation: suppress breakout continuation entries in Downtrend.
    bool disableDowntrendBreakout = false;
    // Research-only ablation: suppress Uptrend pullback continuation entries.
    bool disableUptrendPullback = false;
    // Research-only ablation: suppress Range mean-reversion entries.
    bool disableRangeMeanReversion = false;
    // Research-only ablation: require a valid sentiment observation for Downtrend pullbacks.
    bool requireAvailableSentimentForDowntrendPullback = false;
    // Research-only ablation: suppress Downtrend pullbacks when sentiment is Greed or ExtremeGreed.
    bool disableDowntrendPullbackInGreed = false;
    TrendPullbackBreakoutConfig trend;
    RangeMeanReversionConfig range;
    RegimeBacktestConfig portfolio;
    // Signals before this timestamp are warm-up only and cannot open positions.
    std::int64_t tradeStartTimeMs = 0;
    // Daily sentiment observations become usable only after observedAtMs.
    std::vector<market::MarketSentiment> sentimentSeries;
    // Generate causal regimes/signals without running the legacy isolated portfolio.
    bool signalsOnly = false;
    // Research-only override: use one entry mode for every eligible trend regime,
    // bypassing the matrix's pullback-vs-breakout setup selector while retaining
    // its allowEntry gate, regime stream, risk multiplier, and all execution rules.
    bool forceTrendEntryModeOverride = false;
    // Optional direction-specific research override. Both directions remain enabled.
    bool forceTrendEntryModeByDirection = false;
    TrendEntryMode longTrendEntryMode = TrendEntryMode::PullbackOnly;
    TrendEntryMode shortTrendEntryMode = TrendEntryMode::BreakoutOnly;
};

struct RegimeTransitionEvent {
    std::size_t h1Bar = 0;
    std::int64_t closeTimeMs = 0;
    market::Regime previous = market::Regime::Unknown;
    market::Regime strongest = market::Regime::Unknown;
    market::Regime candidate = market::Regime::Unknown;
    market::Regime current = market::Regime::Unknown;
    double previousScore = 0.0;
    double strongestScore = 0.0;
    // Full decision snapshot for OOS regime-transition diagnostics.
    double uptrendScore = 0.0;
    double downtrendScore = 0.0;
    double rangeScore = 0.0;
    double h1UptrendScore = 0.0;
    double h1DowntrendScore = 0.0;
    double h1RangeScore = 0.0;
    double h4UptrendScore = 0.0;
    double h4DowntrendScore = 0.0;
    double h4RangeScore = 0.0;
    double emaLongSlope = 0.0;
    double emaSpread = 0.0;
    double rangeEfficiency = 0.0;
    double atrPercent = 0.0;
    double adxProxy = 0.0;
    double structureDirection = 0.0;
    market::Regime h4Context = market::Regime::Unknown;
    unsigned consecutiveBars = 0;
    unsigned cooldownRemaining = 0;
    bool changed = false;
    std::string reason;
};

struct RegimeStrategyBacktestResult {
    bool valid = false;
    std::string error;
    RegimeBacktestResult portfolio;
    std::vector<market::Regime> regimes;
    std::vector<RegimeTransitionEvent> transitionEvents;
    // Selected trend decisions, retained for downstream shared-account replay.
    std::vector<BacktestSignal> trendSignals;
    // Long-only trend candidates for bars not assigned to Downtrend or Range.
    std::vector<BacktestSignal> unknownLongSignals;
    std::size_t uptrendBars = 0;
    std::size_t downtrendBars = 0;
    std::size_t rangeBars = 0;
    std::size_t unknownBars = 0;
};

// Replays the existing classifier, state machine and strategy implementations
// over historical candles. Decisions use only candles whose close time is no
// later than the current 15m candle close. Portfolio fills remain next-open.
class RegimeStrategyBacktest {
public:
    RegimeStrategyBacktestResult run(
        const market::KlineSeries& m15,
        const market::KlineSeries& h1,
        const market::KlineSeries& h4,
        const std::vector<FundingEvent>& fundingEvents = {},
        RegimeStrategyBacktestConfig config = {}) const {
        RegimeStrategyBacktestResult out;
        if (!m15.isValid() || !h1.isValid() || !h4.isValid() ||
            m15.interval != "15m" || h1.interval != "1h" || h4.interval != "4h" ||
            m15.symbol != h1.symbol || m15.symbol != h4.symbol) {
            out.error = "invalid_or_mismatched_market_series";
            return out;
        }
        for (std::size_t i = 0; i < config.sentimentSeries.size(); ++i) {
            if (config.sentimentSeries[i].observedAtMs <= 0 ||
                (i > 0 && config.sentimentSeries[i].observedAtMs <=
                              config.sentimentSeries[i - 1].observedAtMs)) {
                out.error = "sentiment_series_timestamps_not_strictly_increasing";
                return out;
            }
        }

        auto pullbackConfig = config.trend;
        pullbackConfig.entryMode = config.requireBreakoutConfirmationForPullback
            ? TrendEntryMode::Combined : TrendEntryMode::PullbackOnly;
        auto breakoutConfig = config.trend;
        breakoutConfig.entryMode = TrendEntryMode::BreakoutOnly;
        auto breakoutRetestConfig = config.trend;
        breakoutRetestConfig.entryMode = TrendEntryMode::BreakoutRetestOnly;
        TrendPullbackBreakoutStrategy pullbackTrend(pullbackConfig);
        TrendPullbackBreakoutStrategy breakoutTrend(breakoutConfig);
        TrendPullbackBreakoutStrategy breakoutRetestTrend(breakoutRetestConfig);
        auto baselineConfig = config.trend;
        baselineConfig.entryMode = TrendEntryMode::Combined;
        TrendPullbackBreakoutStrategy baselineTrend(baselineConfig);
        RangeMeanReversionStrategy range(config.range);
        auto pullbackSignals = pullbackTrend.generate(m15, h1, h4);
        auto breakoutSignals = breakoutTrend.generate(m15, h1, h4);
        auto breakoutRetestSignals = breakoutRetestTrend.generate(m15, h1, h4);
        auto baselineSignals = baselineTrend.generate(m15, h1, h4);
        std::vector<BacktestSignal> trendSignals(m15.candles.size());
        std::vector<BacktestSignal> unknownLongSignals(m15.candles.size());
        std::vector<BacktestSetup> setups(m15.candles.size(), BacktestSetup::Unknown);
        auto rangeSignals = range.generate(m15, h1, h4);
        if (config.tradeStartTimeMs > 0) {
            for (std::size_t i = 0; i < m15.candles.size(); ++i) {
                if (m15.candles[i].closeTimeMs < config.tradeStartTimeMs) {
                    pullbackSignals[i] = BacktestSignal{};
                    breakoutSignals[i] = BacktestSignal{};
                    breakoutRetestSignals[i] = BacktestSignal{};
                    baselineSignals[i] = BacktestSignal{};
                    rangeSignals[i] = BacktestSignal{};
                }
            }
        }
        std::vector<market::Regime> regimes(m15.candles.size(), market::Regime::Unknown);
        market::RegimeStateMachine stateMachine(config.stateMachine);
        market::RegimeClassifier classifier(config.classifier);
        // EMA values are recursive and immutable for a fixed candle series.
        // Build them once per timeframe and reuse during the entire replay.
        const auto h1FeatureCache = classifier.prepare(h1);
        const auto h4FeatureCache = classifier.prepare(h4);
        market::MarketDecisionMatrix decisionMatrix(config.decisionMatrix);
        market::RegimeFeatures latestFeatures;
        std::vector<TradeDecisionSnapshot> decisionSnapshots(m15.candles.size());
        const auto trendStrengthName = [](market::TrendStrength value) {
            switch (value) {
            case market::TrendStrength::Weak: return "weak";
            case market::TrendStrength::Moderate: return "moderate";
            case market::TrendStrength::Strong: return "strong";
            default: return "unavailable";
            }
        };
        const auto volatilityName = [](market::VolatilityBand value) {
            switch (value) {
            case market::VolatilityBand::Low: return "low";
            case market::VolatilityBand::Normal: return "normal";
            case market::VolatilityBand::High: return "high";
            default: return "unavailable";
            }
        };
        const auto sentimentName = [](market::SentimentBand value) {
            switch (value) {
            case market::SentimentBand::ExtremeFear: return "extreme_fear";
            case market::SentimentBand::Fear: return "fear";
            case market::SentimentBand::Neutral: return "neutral";
            case market::SentimentBand::Greed: return "greed";
            case market::SentimentBand::ExtremeGreed: return "extreme_greed";
            default: return "unavailable";
            }
        };
        const auto matrixSetupName = [](market::MatrixSetup value) {
            switch (value) {
            case market::MatrixSetup::TrendPullback: return "trend_pullback";
            case market::MatrixSetup::TrendBreakout: return "trend_breakout";
            case market::MatrixSetup::RangeMeanReversion: return "range_mean_reversion";
            default: return "no_trade";
            }
        };

        std::size_t h1Index = 0;
        std::size_t h4Index = 0;
        std::size_t sentimentIndex = 0;
        market::MarketSentiment latestSentiment;
        std::size_t lastUpdatedH1 = static_cast<std::size_t>(-1);
        for (std::size_t i = 0; i < m15.candles.size(); ++i) {
            const auto closeTime = m15.candles[i].closeTimeMs;
            while (h1Index < h1.candles.size() &&
                   h1.candles[h1Index].closeTimeMs <= closeTime) ++h1Index;
            while (h4Index < h4.candles.size() &&
                   h4.candles[h4Index].closeTimeMs <= closeTime) ++h4Index;
            if (h1Index == 0 || h4Index == 0) continue;

            const std::size_t closedH1 = h1Index - 1;
            if (closedH1 != lastUpdatedH1) {
                // The source series were validated once at replay entry. Pass
                // closed-candle indices directly instead of copying growing prefixes.
                latestFeatures = classifier.extractAt(h1, closedH1, &h1FeatureCache);
                const auto scores = classifier.scoreAt(
                    h1, closedH1, h4, h4Index - 1,
                    &h1FeatureCache, &h4FeatureCache);
                const auto update = stateMachine.update(
                    scores, h1.candles[closedH1].closeTimeMs, true);
                if (update.reason &&
                    (update.reason[0] == 'c' || update.changed)) {
                    RegimeTransitionEvent event;
                    event.h1Bar = closedH1;
                    event.closeTimeMs = h1.candles[closedH1].closeTimeMs;
                    event.previous = update.previous;
                    event.strongest = scores.strongest();
                    event.candidate = update.candidate;
                    event.current = update.current;
                    event.previousScore = scores.score(update.previous);
                    event.strongestScore = scores.score(event.strongest);
                    event.uptrendScore = scores.score(market::Regime::Uptrend);
                    event.downtrendScore = scores.score(market::Regime::Downtrend);
                    event.rangeScore = scores.score(market::Regime::Range);
                    const auto h1RawScores = classifier.score(latestFeatures);
                    const auto h4Features = classifier.extractAt(
                        h4, h4Index - 1, &h4FeatureCache);
                    const auto h4Scores = classifier.score(h4Features);
                    event.h1UptrendScore = h1RawScores.score(market::Regime::Uptrend);
                    event.h1DowntrendScore = h1RawScores.score(market::Regime::Downtrend);
                    event.h1RangeScore = h1RawScores.score(market::Regime::Range);
                    event.h4UptrendScore = h4Scores.score(market::Regime::Uptrend);
                    event.h4DowntrendScore = h4Scores.score(market::Regime::Downtrend);
                    event.h4RangeScore = h4Scores.score(market::Regime::Range);
                    event.h4Context = h4Scores.strongest();
                    event.emaLongSlope = latestFeatures.emaLongSlope;
                    event.emaSpread = latestFeatures.emaSlow > 0.0
                        ? (latestFeatures.emaFast - latestFeatures.emaSlow) /
                          latestFeatures.emaSlow : 0.0;
                    event.rangeEfficiency = latestFeatures.rangeEfficiency;
                    event.atrPercent = latestFeatures.atrPercent;
                    event.adxProxy = latestFeatures.adxProxy;
                    event.structureDirection = latestFeatures.structureDirection;
                    event.consecutiveBars = update.consecutiveBars;
                    event.cooldownRemaining = update.cooldownRemaining;
                    event.changed = update.changed;
                    event.reason = update.reason;
                    out.transitionEvents.push_back(std::move(event));
                }
                lastUpdatedH1 = closedH1;
            }
            regimes[i] = stateMachine.current();
            while (sentimentIndex < config.sentimentSeries.size() &&
                   config.sentimentSeries[sentimentIndex].observedAtMs <= closeTime)
                latestSentiment = config.sentimentSeries[sentimentIndex++];
            const auto sentimentAssessment = market::assessSentiment(latestSentiment, closeTime);
            const auto matrixDecision = decisionMatrix.evaluate(
                regimes[i], latestFeatures, sentimentAssessment);
            auto& snapshot = decisionSnapshots[i];
            snapshot.available = latestFeatures.valid;
            snapshot.matrixEnabled = config.useDecisionMatrix;
            snapshot.emaFast = latestFeatures.emaFast;
            snapshot.emaSlow = latestFeatures.emaSlow;
            snapshot.emaLong = latestFeatures.emaLong;
            snapshot.emaLongSlope = latestFeatures.emaLongSlope;
            snapshot.adxProxy = latestFeatures.adxProxy;
            snapshot.atrPercent = latestFeatures.atrPercent;
            snapshot.rangeEfficiency = latestFeatures.rangeEfficiency;
            snapshot.structureDirection = latestFeatures.structureDirection;
            snapshot.sentimentScore = latestSentiment.value;
            snapshot.sentimentObservedAtMs = latestSentiment.observedAtMs;
            snapshot.sentimentAvailable = sentimentAssessment.valid;
            snapshot.trendStrength = trendStrengthName(matrixDecision.trendStrength);
            snapshot.volatilityBand = volatilityName(matrixDecision.volatility);
            snapshot.sentimentBand = sentimentName(sentimentAssessment.band);
            snapshot.matrixSetup = matrixSetupName(matrixDecision.setup);
            snapshot.matrixReason = matrixDecision.reason ? matrixDecision.reason : "unknown";
            if (!config.useDecisionMatrix) {
                if (regimes[i] == market::Regime::Uptrend ||
                    regimes[i] == market::Regime::Downtrend) {
                    trendSignals[i] = baselineSignals[i];
                    if (trendSignals[i].valid) setups[i] = BacktestSetup::TrendCombined;
                    trendSignals[i].riskMultiplier = 1.0;
                    rangeSignals[i] = BacktestSignal{};
                } else if (regimes[i] == market::Regime::Range) {
                    rangeSignals[i].riskMultiplier = 1.0;
                    if (rangeSignals[i].valid) setups[i] = BacktestSetup::RangeMeanReversion;
                    trendSignals[i] = BacktestSignal{};
                } else {
                    trendSignals[i] = BacktestSignal{};
                    rangeSignals[i] = BacktestSignal{};
                }
            } else if (regimes[i] == market::Regime::Range) {
                if (matrixDecision.allowEntry &&
                    matrixDecision.setup == market::MatrixSetup::RangeMeanReversion &&
                    !config.disableRangeMeanReversion) {
                    rangeSignals[i].riskMultiplier = matrixDecision.riskMultiplier;
                    if (rangeSignals[i].valid) setups[i] = BacktestSetup::RangeMeanReversion;
                }
                else rangeSignals[i] = BacktestSignal{};
                trendSignals[i] = BacktestSignal{};
            } else if (regimes[i] == market::Regime::Uptrend ||
                       regimes[i] == market::Regime::Downtrend) {
                if ((config.forceTrendEntryModeOverride ||
                     config.forceTrendEntryModeByDirection) && matrixDecision.allowEntry) {
                    const auto mode = config.forceTrendEntryModeByDirection
                        ? (regimes[i] == market::Regime::Uptrend
                            ? config.longTrendEntryMode : config.shortTrendEntryMode)
                        : config.trend.entryMode;
                    switch (mode) {
                    case TrendEntryMode::PullbackOnly:
                        trendSignals[i] = pullbackSignals[i];
                        if (trendSignals[i].valid) setups[i] = BacktestSetup::TrendPullback;
                        break;
                    case TrendEntryMode::BreakoutOnly:
                        trendSignals[i] = breakoutSignals[i];
                        if (trendSignals[i].valid) setups[i] = BacktestSetup::TrendBreakout;
                        break;
                    case TrendEntryMode::BreakoutRetestOnly:
                        trendSignals[i] = breakoutRetestSignals[i];
                        if (trendSignals[i].valid) setups[i] = BacktestSetup::TrendBreakout;
                        break;
                    case TrendEntryMode::Combined:
                    default:
                        trendSignals[i] = baselineSignals[i];
                        if (trendSignals[i].valid) setups[i] = BacktestSetup::TrendCombined;
                        break;
                    }
                    trendSignals[i].riskMultiplier = matrixDecision.riskMultiplier;
                } else if (matrixDecision.allowEntry &&
                    matrixDecision.setup == market::MatrixSetup::TrendPullback &&
                    !(config.disableUptrendPullback &&
                      regimes[i] == market::Regime::Uptrend) &&
                    !(config.requireAvailableSentimentForDowntrendPullback &&
                      regimes[i] == market::Regime::Downtrend &&
                      !sentimentAssessment.valid) &&
                    !(config.disableDowntrendPullbackInGreed &&
                      regimes[i] == market::Regime::Downtrend &&
                      (sentimentAssessment.band == market::SentimentBand::Greed ||
                       sentimentAssessment.band == market::SentimentBand::ExtremeGreed))) {
                    trendSignals[i] = pullbackSignals[i];
                    if (trendSignals[i].valid) setups[i] = BacktestSetup::TrendPullback;
                    trendSignals[i].riskMultiplier = matrixDecision.riskMultiplier;
                } else if (matrixDecision.allowEntry &&
                           matrixDecision.setup == market::MatrixSetup::TrendBreakout &&
                           !(config.disableDowntrendBreakout &&
                             regimes[i] == market::Regime::Downtrend)) {
                    trendSignals[i] = breakoutSignals[i];
                    if (trendSignals[i].valid) setups[i] = BacktestSetup::TrendBreakout;
                    trendSignals[i].riskMultiplier = matrixDecision.riskMultiplier;
                } else trendSignals[i] = BacktestSignal{};
                rangeSignals[i] = BacktestSignal{};
            } else {
                trendSignals[i] = BacktestSignal{};
                rangeSignals[i] = BacktestSignal{};
                // Unknown is the residual regime: permit only the existing
                // baseline strategy's Long signal. Short and Range routing
                // remain owned by their original sleeves.
                if (regimes[i] == market::Regime::Unknown &&
                    baselineSignals[i].valid &&
                    baselineSignals[i].side == TradeSide::Long) {
                    unknownLongSignals[i] = baselineSignals[i];
                    unknownLongSignals[i].riskMultiplier = 1.0;
                }
            }
            switch (regimes[i]) {
            case market::Regime::Uptrend: ++out.uptrendBars; break;
            case market::Regime::Downtrend: ++out.downtrendBars; break;
            case market::Regime::Range: ++out.rangeBars; break;
            case market::Regime::Unknown: ++out.unknownBars; break;
            }
        }

        if (!config.signalsOnly) {
            out.portfolio = RegimePortfolioBacktest{}.run(
                m15, regimes, trendSignals, trendSignals, rangeSignals,
                fundingEvents, config.portfolio, setups, decisionSnapshots);
            if (!out.portfolio.valid) {
                out.error = "portfolio_backtest_rejected_input_or_result";
                return out;
            }
        }
        out.regimes = std::move(regimes);
        out.trendSignals = std::move(trendSignals);
        out.unknownLongSignals = std::move(unknownLongSignals);
        out.valid = true;
        return out;
    }
};

} // namespace research
