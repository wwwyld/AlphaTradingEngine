#pragma once

#include "research/RegimeStrategyBacktest.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace research {

struct RegimeWalkForwardConfig {
    std::size_t trainBars = 6U * 30U * 96U;
    std::size_t testBars = 30U * 96U;
    RegimeStrategyBacktestConfig base;
    // Optional per-fold candidate lock for controlled ablation experiments.
    // When provided, variants reuse the baseline-selected candidate in each fold.
    std::vector<std::size_t> fixedCandidateByFold;
};

struct RegimeWalkForwardFold {
    std::size_t trainStart = 0;
    std::size_t trainEnd = 0;
    std::size_t testStart = 0;
    std::size_t testEnd = 0;
    std::size_t selectedCandidate = 0;
    double trainReturn = 0.0;
    double trainMaxDrawdown = 0.0;
    double testStartEquity = 0.0;
    double testEndEquity = 0.0;
    double testReturn = 0.0;
    double testMaxDrawdown = 0.0;
    std::size_t testTrades = 0;
    double testFees = 0.0;
    double testFunding = 0.0;
    std::vector<RegimeBacktestTrade> testLedger;
    std::vector<market::Regime> testRegimes;
    std::vector<RegimeTransitionEvent> testTransitionEvents;
};

struct RegimeWalkForwardResult {
    bool valid = false;
    std::string error;
    std::size_t folds = 0;
    double initialEquity = 0.0;
    double finalEquity = 0.0;
    double totalReturn = 0.0;
    double maxFoldDrawdown = 0.0;
    std::size_t trades = 0;
    std::size_t wins = 0;
    double winRate = 0.0;
    double fees = 0.0;
    double funding = 0.0;
    std::vector<RegimeWalkForwardFold> ledger;
};

// Expanding-history, rolling OOS evaluation. Each fold tunes a small,
// predeclared parameter set on the training interval, then freezes the
// selected configuration for the following test interval. Earlier candles
// remain available for indicator/state warm-up but cannot generate trades.
class RegimeWalkForwardBacktest {
public:
    RegimeWalkForwardResult run(
        const market::KlineSeries& m15,
        const market::KlineSeries& h1,
        const market::KlineSeries& h4,
        const std::vector<FundingEvent>& funding,
        RegimeWalkForwardConfig config = {}) const {
        RegimeWalkForwardResult out;
        out.initialEquity = config.base.portfolio.initialEquity;
        out.finalEquity = out.initialEquity;
        if (!m15.isValid() || !h1.isValid() || !h4.isValid() ||
            m15.interval != "15m" || h1.interval != "1h" || h4.interval != "4h" ||
            m15.symbol != h1.symbol || m15.symbol != h4.symbol ||
            config.trainBars == 0 || config.testBars == 0 ||
            m15.candles.size() < config.trainBars + config.testBars ||
            !std::isfinite(out.initialEquity) || out.initialEquity <= 0.0 ||
            (!config.fixedCandidateByFold.empty() &&
             config.fixedCandidateByFold.size() !=
                 (m15.candles.size() - config.trainBars) / config.testBars)) {
            out.error = "invalid_series_or_walk_forward_window";
            return out;
        }

        std::vector<RegimeStrategyBacktestConfig> candidates;
        candidates.push_back(config.base);
        auto slowerBreakout = config.base;
        slowerBreakout.trend.breakoutLookback = 30;
        slowerBreakout.trend.pullbackLookback = 10;
        candidates.push_back(slowerBreakout);
        auto widerStop = config.base;
        widerStop.trend.atrStopMultiplier = 2.0;
        candidates.push_back(widerStop);
        auto stricterRange = config.base;
        stricterRange.range.bandDeviation = 2.25;
        stricterRange.range.longRsiMax = 40.0;
        stricterRange.range.shortRsiMin = 60.0;
        candidates.push_back(stricterRange);

        const auto prefix = [](const market::KlineSeries& source, std::int64_t endTime) {
            market::KlineSeries result{source.symbol, source.interval, {}};
            const auto end = std::upper_bound(source.candles.begin(), source.candles.end(), endTime,
                [](std::int64_t time, const market::Candle& candle) {
                    return time < candle.closeTimeMs;
                });
            result.candles.assign(source.candles.begin(), end);
            return result;
        };
        const auto fundingPrefix = [&](std::int64_t endTime) {
            std::vector<FundingEvent> result;
            const auto end = std::upper_bound(funding.begin(), funding.end(), endTime,
                [](std::int64_t time, const FundingEvent& event) {
                    return time < event.timestampMs;
                });
            result.assign(funding.begin(), end);
            return result;
        };

        double equity = out.initialEquity;
        for (std::size_t testStart = config.trainBars;
             testStart + config.testBars <= m15.candles.size();
             testStart += config.testBars) {
            const std::size_t trainStart = testStart - config.trainBars;
            const std::size_t testEnd = testStart + config.testBars;
            const std::int64_t trainStartTime = m15.candles[trainStart].openTimeMs;
            const std::int64_t trainEndTime = m15.candles[testStart - 1].closeTimeMs;
            const std::int64_t testStartTime = m15.candles[testStart].openTimeMs;
            const std::int64_t testEndTime = m15.candles[testEnd - 1].closeTimeMs;

            const auto train15 = prefix(m15, trainEndTime);
            const auto train1h = prefix(h1, trainEndTime);
            const auto train4h = prefix(h4, trainEndTime);
            const auto trainFunding = fundingPrefix(trainEndTime);

            std::size_t selected = 0;
            double bestScore = -1.0e100;
            double bestReturn = 0.0;
            double bestDrawdown = 0.0;
            bool foundCandidate = false;
            const std::size_t foldIndex = (testStart - config.trainBars) / config.testBars;
            if (!config.fixedCandidateByFold.empty()) {
                selected = config.fixedCandidateByFold[foldIndex];
                if (selected >= candidates.size()) {
                    out.error = "fixed_candidate_index_out_of_range";
                    return out;
                }
                // Candidate choice is inherited from the baseline fold. Train
                // diagnostics are also measured with baseline exit timing so
                // only the OOS exit policy differs in the controlled variant.
                auto candidateConfig = candidates[selected];
                candidateConfig.tradeStartTimeMs = trainStartTime;
                candidateConfig.portfolio.initialEquity = out.initialEquity;
                candidateConfig.portfolio.transitionExitDelayBars = 0;
                candidateConfig.portfolio.downtrendToRangeExitDelayBars = 0;
                candidateConfig.portfolio.downtrendToRangeDelayMinEfficiency = -1.0;
                const auto trained = RegimeStrategyBacktest{}.run(
                    train15, train1h, train4h, trainFunding, candidateConfig);
                if (!trained.valid) {
                    out.error = "fixed_training_candidate_rejected";
                    return out;
                }
                bestReturn = trained.portfolio.totalReturn;
                bestDrawdown = trained.portfolio.maxDrawdown;
                foundCandidate = true;
            } else {
                for (std::size_t candidate = 0; candidate < candidates.size(); ++candidate) {
                    auto candidateConfig = candidates[candidate];
                    candidateConfig.tradeStartTimeMs = trainStartTime;
                    candidateConfig.portfolio.initialEquity = out.initialEquity;
                    candidateConfig.portfolio.transitionExitDelayBars = 0;
                    candidateConfig.portfolio.downtrendToRangeExitDelayBars = 0;
                candidateConfig.portfolio.downtrendToRangeDelayMinEfficiency = -1.0;
                    const auto trained = RegimeStrategyBacktest{}.run(
                        train15, train1h, train4h, trainFunding, candidateConfig);
                    if (!trained.valid) continue;
                    // Penalize drawdown while selecting; all costs are already
                    // reflected in net equity. This is a fixed rule, not tuned.
                    const double score = trained.portfolio.totalReturn -
                                         0.75 * trained.portfolio.maxDrawdown;
                    if (!foundCandidate || score > bestScore) {
                        foundCandidate = true;
                        selected = candidate;
                        bestScore = score;
                        bestReturn = trained.portfolio.totalReturn;
                        bestDrawdown = trained.portfolio.maxDrawdown;
                    }
                }
            }
            if (!foundCandidate) {
                out.error = "all_training_candidates_rejected";
                return out;
            }

            auto testConfig = candidates[selected];
            testConfig.tradeStartTimeMs = testStartTime;
            testConfig.portfolio.initialEquity = equity;
            const auto test15 = prefix(m15, testEndTime);
            const auto test1h = prefix(h1, testEndTime);
            const auto test4h = prefix(h4, testEndTime);
            const auto testFunding = fundingPrefix(testEndTime);
            const auto tested = RegimeStrategyBacktest{}.run(
                test15, test1h, test4h, testFunding, testConfig);
            if (!tested.valid) {
                out.error = "out_of_sample_backtest_rejected_input";
                return out;
            }

            const auto& p = tested.portfolio;
            RegimeWalkForwardFold fold;
            fold.trainStart = trainStart;
            fold.trainEnd = testStart;
            fold.testStart = testStart;
            fold.testEnd = testEnd;
            fold.selectedCandidate = selected;
            fold.trainReturn = bestReturn;
            fold.trainMaxDrawdown = bestDrawdown;
            fold.testStartEquity = equity;
            fold.testEndEquity = p.finalEquity;
            fold.testReturn = p.totalReturn;
            fold.testMaxDrawdown = p.maxDrawdown;
            fold.testTrades = p.trades;
            fold.testFees = p.totalFees;
            fold.testFunding = p.totalFunding;
            fold.testLedger = p.ledger;
            fold.testRegimes = tested.regimes;
            for (const auto& event : tested.transitionEvents) {
                if (event.closeTimeMs >= testStartTime)
                    fold.testTransitionEvents.push_back(event);
            }
            out.ledger.push_back(fold);

            equity = p.finalEquity;
            out.maxFoldDrawdown = std::max(out.maxFoldDrawdown, p.maxDrawdown);
            out.trades += p.trades;
            out.wins += p.wins;
            out.fees += p.totalFees;
            out.funding += p.totalFunding;
        }

        out.folds = out.ledger.size();
        if (out.folds == 0 || !std::isfinite(equity) || equity <= 0.0) {
            out.error = "no_valid_out_of_sample_folds";
            return out;
        }
        out.finalEquity = equity;
        out.totalReturn = equity / out.initialEquity - 1.0;
        out.winRate = out.trades == 0 ? 0.0 :
            static_cast<double>(out.wins) / static_cast<double>(out.trades);
        out.valid = true;
        return out;
    }
};

} // namespace research
