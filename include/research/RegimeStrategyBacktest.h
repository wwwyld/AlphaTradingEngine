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
    TrendPullbackBreakoutConfig trend;
    RangeMeanReversionConfig range;
    RegimeBacktestConfig portfolio;
    // Signals before this timestamp are warm-up only and cannot open positions.
    std::int64_t tradeStartTimeMs = 0;
    // Daily sentiment observations become usable only after observedAtMs.
    std::vector<market::MarketSentiment> sentimentSeries;
};

struct RegimeStrategyBacktestResult {
    bool valid = false;
    std::string error;
    RegimeBacktestResult portfolio;
    std::vector<market::Regime> regimes;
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
        pullbackConfig.entryMode = TrendEntryMode::PullbackOnly;
        auto breakoutConfig = config.trend;
        breakoutConfig.entryMode = TrendEntryMode::BreakoutOnly;
        TrendPullbackBreakoutStrategy pullbackTrend(pullbackConfig);
        TrendPullbackBreakoutStrategy breakoutTrend(breakoutConfig);
        auto baselineConfig = config.trend;
        baselineConfig.entryMode = TrendEntryMode::Combined;
        TrendPullbackBreakoutStrategy baselineTrend(baselineConfig);
        RangeMeanReversionStrategy range(config.range);
        auto pullbackSignals = pullbackTrend.generate(m15, h1, h4);
        auto breakoutSignals = breakoutTrend.generate(m15, h1, h4);
        auto baselineSignals = baselineTrend.generate(m15, h1, h4);
        std::vector<BacktestSignal> trendSignals(m15.candles.size());
        std::vector<BacktestSetup> setups(m15.candles.size(), BacktestSetup::Unknown);
        auto rangeSignals = range.generate(m15, h1, h4);
        if (config.tradeStartTimeMs > 0) {
            for (std::size_t i = 0; i < m15.candles.size(); ++i) {
                if (m15.candles[i].closeTimeMs < config.tradeStartTimeMs) {
                    pullbackSignals[i] = BacktestSignal{};
                    breakoutSignals[i] = BacktestSignal{};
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
                stateMachine.update(scores, h1.candles[closedH1].closeTimeMs, true);
                lastUpdatedH1 = closedH1;
            }
            regimes[i] = stateMachine.current();
            while (sentimentIndex < config.sentimentSeries.size() &&
                   config.sentimentSeries[sentimentIndex].observedAtMs <= closeTime)
                latestSentiment = config.sentimentSeries[sentimentIndex++];
            const auto sentimentAssessment = market::assessSentiment(latestSentiment, closeTime);
            const auto matrixDecision = decisionMatrix.evaluate(
                regimes[i], latestFeatures, sentimentAssessment);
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
                    matrixDecision.setup == market::MatrixSetup::RangeMeanReversion) {
                    rangeSignals[i].riskMultiplier = matrixDecision.riskMultiplier;
                    if (rangeSignals[i].valid) setups[i] = BacktestSetup::RangeMeanReversion;
                }
                else rangeSignals[i] = BacktestSignal{};
                trendSignals[i] = BacktestSignal{};
            } else if (regimes[i] == market::Regime::Uptrend ||
                       regimes[i] == market::Regime::Downtrend) {
                if (matrixDecision.allowEntry &&
                    matrixDecision.setup == market::MatrixSetup::TrendPullback) {
                    trendSignals[i] = pullbackSignals[i];
                    if (trendSignals[i].valid) setups[i] = BacktestSetup::TrendPullback;
                    trendSignals[i].riskMultiplier = matrixDecision.riskMultiplier;
                } else if (matrixDecision.allowEntry &&
                           matrixDecision.setup == market::MatrixSetup::TrendBreakout) {
                    trendSignals[i] = breakoutSignals[i];
                    if (trendSignals[i].valid) setups[i] = BacktestSetup::TrendBreakout;
                    trendSignals[i].riskMultiplier = matrixDecision.riskMultiplier;
                } else trendSignals[i] = BacktestSignal{};
                rangeSignals[i] = BacktestSignal{};
            } else {
                trendSignals[i] = BacktestSignal{};
                rangeSignals[i] = BacktestSignal{};
            }
            switch (regimes[i]) {
            case market::Regime::Uptrend: ++out.uptrendBars; break;
            case market::Regime::Downtrend: ++out.downtrendBars; break;
            case market::Regime::Range: ++out.rangeBars; break;
            case market::Regime::Unknown: ++out.unknownBars; break;
            }
        }

        out.portfolio = RegimePortfolioBacktest{}.run(
            m15, regimes, trendSignals, trendSignals, rangeSignals,
            fundingEvents, config.portfolio, setups);
        if (!out.portfolio.valid) {
            out.error = "portfolio_backtest_rejected_input_or_result";
            return out;
        }
        out.regimes = std::move(regimes);
        out.valid = true;
        return out;
    }
};

} // namespace research
