#pragma once

#include "research/SharedRegimeGridPortfolioBacktest.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <iterator>
#include <string>
#include <vector>

namespace research {

struct SharedRegimeGridTournamentConfig {
    // Six months of causal warm-up followed by 30 consecutive 30-day OOS folds.
    std::size_t trainBars = 6U * 30U * 96U;
    std::size_t testBars = 30U * 96U;
    std::size_t maxFolds = 30;
    std::int64_t fundingLookbackMs = 30LL * 24LL * 60LL * 60LL * 1000LL;
    double estimatedHoldingHours = 24.0;
    SharedRegimeGridPortfolioBacktestConfig base;
};

struct SharedRegimeGridTournamentFold {
    std::int64_t startTimeMs = 0;
    std::int64_t endTimeMs = 0;
    std::size_t trades = 0;
    std::size_t wins = 0;
    double fees = 0.0;
    double slippage = 0.0;
    double funding = 0.0;
    double netPnl = 0.0;
};

struct SharedRegimeGridTournamentGroup {
    bool valid = false;
    std::string error;
    std::string name;
    std::size_t folds = 0;
    double initialEquity = 0.0;
    double finalEquity = 0.0;
    double netReturn = 0.0;
    double maxDrawdown = 0.0;
    double grossPnl = 0.0;
    double netPnl = 0.0;
    double fees = 0.0;
    double slippage = 0.0;
    double funding = 0.0;
    double profitFactor = 0.0;
    double winRate = 0.0;
    std::size_t trades = 0;
    std::size_t wins = 0;
    std::size_t trendTrades = 0;
    std::size_t gridTrades = 0;
    std::size_t maxConsecutiveLosses = 0;
    std::size_t regimeTransitions = 0;
    std::size_t gridPlanRevisions = 0;
    std::size_t eligibleGridRevisions = 0;
    std::size_t proposedGridLevels = 0;
    std::size_t acceptedGridLevels = 0;
    std::vector<SharedRegimeGridTournamentFold> foldLedger;
    std::vector<SharedPortfolioExecutionTrade> tradeLedger;
};

struct SharedRegimeGridTournamentResult {
    bool valid = false;
    std::string error;
    std::size_t folds = 0;
    std::int64_t oosStartTimeMs = 0;
    std::int64_t oosEndTimeMs = 0;
    double estimatedGridFundingCostRate = 0.0;
    SharedRegimeGridTournamentGroup g0;
    SharedRegimeGridTournamentGroup g1;
    SharedRegimeGridTournamentGroup g2;
    SharedRegimeGridTournamentGroup matrixGridTuned;
    SharedRegimeGridTournamentGroup sentimentGridTuned;
    // Paired ablation: G2 strategy and baseline grid, but trend stops activate 4h after entry.
    SharedRegimeGridTournamentGroup trendStopDelay4h;
    SharedRegimeGridTournamentGroup trendLongStopDelay4h;
    SharedRegimeGridTournamentGroup trendShortStopDelay4h;
    SharedRegimeGridTournamentGroup trendStopDelayEmergency15R;
    SharedRegimeGridTournamentGroup trendStopDelayEmergency20R;
    std::string selectedGridCandidate;
    bool gridCandidatePassedTrainingGate = false;
    std::size_t trainingGridTrades = 0;
    double trainingGridNetPnl = 0.0;
    double trainingGridProfitFactor = 0.0;
};

// Paired G0/G1/G2 replay. Strategy signals are generated once per group from
// causal multi-timeframe inputs; all OOS folds run continuously in one shared
// account so positions are not artificially liquidated at monthly boundaries.
class SharedRegimeGridTournamentBacktest {
    static market::KlineSeries prefix(const market::KlineSeries& source,
                                      std::int64_t endTimeMs) {
        market::KlineSeries out{source.symbol, source.interval, {}};
        const auto end = std::upper_bound(
            source.candles.begin(), source.candles.end(), endTimeMs,
            [](std::int64_t time, const market::Candle& candle) {
                return time < candle.closeTimeMs;
            });
        out.candles.assign(source.candles.begin(), end);
        return out;
    }

    static market::KlineSeries minuteSlice(const market::KlineSeries& source,
                                           std::int64_t startTimeMs,
                                           std::int64_t endTimeMs) {
        market::KlineSeries out{source.symbol, source.interval, {}};
        const auto begin = std::lower_bound(
            source.candles.begin(), source.candles.end(), startTimeMs,
            [](const market::Candle& candle, std::int64_t time) {
                return candle.openTimeMs < time;
            });
        const auto end = std::upper_bound(
            begin, source.candles.end(), endTimeMs,
            [](std::int64_t time, const market::Candle& candle) {
                return time < candle.openTimeMs;
            });
        out.candles.assign(begin, end);
        return out;
    }

    static SharedRegimeGridTournamentGroup runGroup(
        const char* name,
        const market::KlineSeries& minuteOos,
        const market::KlineSeries& m15,
        const market::KlineSeries& h1,
        const std::vector<FundingEvent>& fundingOos,
        const RegimeStrategyBacktestResult& generated,
        const std::vector<market::Candle>& m15Candles,
        std::size_t trainBars,
        std::size_t testBars,
        std::size_t folds,
        SharedRegimeGridPortfolioBacktestConfig config) {
        SharedRegimeGridTournamentGroup out;
        out.name = name;
        out.initialEquity = config.execution.initialEquity;
        out.finalEquity = out.initialEquity;
        if (!generated.valid || generated.regimes.size() != m15.candles.size() ||
            generated.trendSignals.size() != m15.candles.size() ||
            minuteOos.candles.empty()) {
            out.error = "invalid_precomputed_group_signals";
            return out;
        }

        const auto replay = SharedRegimeGridPortfolioBacktest{}.runPrepared(
            minuteOos, m15, h1, generated.regimes, generated.trendSignals,
            fundingOos, config);
        if (!replay.valid) {
            out.error = replay.error;
            return out;
        }

        out.finalEquity = replay.portfolio.execution.finalEquity;
        out.netReturn = out.initialEquity > 0.0
            ? out.finalEquity / out.initialEquity - 1.0 : 0.0;
        out.maxDrawdown = replay.portfolio.execution.maxDrawdown;
        out.grossPnl = replay.portfolio.execution.grossPnl;
        out.netPnl = replay.portfolio.execution.netPnl;
        out.fees = replay.portfolio.execution.totalFees;
        out.slippage = replay.portfolio.execution.totalSlippage;
        out.funding = replay.portfolio.execution.totalFunding;
        out.trades = replay.portfolio.execution.trades.size();
        out.gridPlanRevisions = replay.gridPlanRevisions;
        out.eligibleGridRevisions = replay.eligibleGridRevisions;
        out.proposedGridLevels = replay.proposedGridLevels;
        out.acceptedGridLevels = replay.acceptedGridLevels;
        out.tradeLedger = replay.portfolio.execution.trades;
        out.foldLedger.resize(folds);
        out.folds = folds;

        for (std::size_t i = 0; i < folds; ++i) {
            const std::size_t first = trainBars + i * testBars;
            const std::size_t last = first + testBars;
            out.foldLedger[i].startTimeMs = m15Candles[first].openTimeMs;
            out.foldLedger[i].endTimeMs = m15Candles[last - 1].closeTimeMs;
        }
        double winningNet = 0.0;
        double losingNet = 0.0;
        std::size_t consecutiveLosses = 0;
        for (const auto& trade : out.tradeLedger) {
            if (trade.exitBar >= minuteOos.candles.size()) {
                out.error = "trade_exit_bar_out_of_oos_range";
                return out;
            }
            if (trade.sleeve == SharedPortfolioSleeve::Trend) ++out.trendTrades;
            else ++out.gridTrades;
            if (trade.netPnl > 0.0) {
                ++out.wins;
                winningNet += trade.netPnl;
                consecutiveLosses = 0;
            } else if (trade.netPnl < 0.0) {
                losingNet += -trade.netPnl;
                ++consecutiveLosses;
                out.maxConsecutiveLosses = std::max(
                    out.maxConsecutiveLosses, consecutiveLosses);
            }
            const auto exitTime = minuteOos.candles[trade.exitBar].openTimeMs;
            const auto foldIndex = std::min(
                folds - 1,
                static_cast<std::size_t>(
                    std::max<std::int64_t>(0, exitTime - out.foldLedger.front().startTimeMs) /
                    (static_cast<std::int64_t>(testBars) * 900000)));
            auto& fold = out.foldLedger[foldIndex];
            ++fold.trades;
            if (trade.netPnl > 0.0) ++fold.wins;
            fold.fees += trade.fees;
            fold.slippage += trade.totalSlippage;
            fold.funding += trade.funding;
            fold.netPnl += trade.netPnl;
        }
        out.profitFactor = losingNet > 0.0
            ? winningNet / losingNet
            : (winningNet > 0.0 ? std::numeric_limits<double>::infinity() : 0.0);
        out.winRate = out.trades > 0
            ? static_cast<double>(out.wins) / static_cast<double>(out.trades) : 0.0;
        for (const auto& event : generated.transitionEvents) {
            if (event.changed &&
                event.closeTimeMs >= out.foldLedger.front().startTimeMs &&
                event.closeTimeMs <= out.foldLedger.back().endTimeMs)
                ++out.regimeTransitions;
        }
        out.valid = true;
        return out;
    }

    struct GridCandidate {
        std::string name;
        DynamicRangeBoundsConfig bounds;
        RangeGridPlanConfig grid;
    };

    struct GridCandidateScore {
        GridCandidate candidate;
        std::size_t trades = 0;
        double netPnl = 0.0;
        double winningNet = 0.0;
        double losingNet = 0.0;
        double profitFactor = 0.0;
        bool passed = false;
    };

    static GridCandidateScore scoreGridCandidate(
        const GridCandidate& candidate,
        const market::KlineSeries& minuteTraining,
        const market::KlineSeries& m15Training,
        const market::KlineSeries& h1Training,
        const std::vector<market::Regime>& regimes,
        const std::vector<BacktestSignal>& trendSignals,
        const std::vector<FundingEvent>& fundingTraining,
        SharedRegimeGridPortfolioBacktestConfig config) {
        GridCandidateScore score;
        score.candidate = candidate;
        config.bounds = candidate.bounds;
        config.grid = candidate.grid;
        const auto replay = SharedRegimeGridPortfolioBacktest{}.runPrepared(
            minuteTraining, m15Training, h1Training, regimes, trendSignals,
            fundingTraining, config);
        if (!replay.valid) return score;
        for (const auto& trade : replay.portfolio.execution.trades) {
            if (trade.sleeve != SharedPortfolioSleeve::DynamicGrid) continue;
            ++score.trades;
            score.netPnl += trade.netPnl;
            if (trade.netPnl > 0.0) score.winningNet += trade.netPnl;
            else if (trade.netPnl < 0.0) score.losingNet += -trade.netPnl;
        }
        score.profitFactor = score.losingNet > 0.0
            ? score.winningNet / score.losingNet
            : (score.winningNet > 0.0
                ? std::numeric_limits<double>::infinity() : 0.0);
        // A candidate is eligible for OOS promotion only if its training
        // ledger contains enough observations and is net-profitable after costs.
        score.passed = score.trades >= 5 && score.netPnl > 0.0 &&
                       score.profitFactor > 1.0;
        return score;
    }

public:
    SharedRegimeGridTournamentResult run(
        const market::KlineSeries& minuteBars,
        const market::KlineSeries& m15,
        const market::KlineSeries& h1,
        const market::KlineSeries& h4,
        const std::vector<FundingEvent>& funding,
        SharedRegimeGridTournamentConfig config = {}) const {
        SharedRegimeGridTournamentResult out;
        const auto fail = [&](const char* message) {
            out.valid = false;
            out.error = message;
            return out;
        };
        if (!minuteBars.isValid() || !m15.isValid() || !h1.isValid() ||
            !h4.isValid() || minuteBars.interval != "1m" ||
            m15.interval != "15m" || h1.interval != "1h" ||
            h4.interval != "4h" || minuteBars.symbol != m15.symbol ||
            minuteBars.symbol != h1.symbol || minuteBars.symbol != h4.symbol ||
            config.trainBars == 0 || config.testBars == 0 ||
            config.maxFolds == 0 || config.fundingLookbackMs <= 0 ||
            !std::isfinite(config.estimatedHoldingHours) ||
            config.estimatedHoldingHours <= 0.0 ||
            m15.candles.size() < config.trainBars + config.testBars)
            return fail("invalid_or_insufficient_tournament_input");

        for (std::size_t i = 0; i < funding.size(); ++i) {
            if (funding[i].timestampMs <= 0 ||
                !std::isfinite(funding[i].markPrice) || funding[i].markPrice <= 0.0 ||
                !std::isfinite(funding[i].fundingRate) ||
                (i && funding[i].timestampMs <= funding[i - 1].timestampMs))
                return fail("invalid_or_unordered_tournament_funding");
        }

        const std::size_t folds = std::min(
            config.maxFolds,
            (m15.candles.size() - config.trainBars) / config.testBars);
        if (folds == 0) return fail("no_complete_oos_folds");
        const std::size_t oosStartIndex = config.trainBars;
        const std::size_t oosEndIndex = oosStartIndex + folds * config.testBars;
        const auto startTime = m15.candles[oosStartIndex].openTimeMs;
        const auto endTime = m15.candles[oosEndIndex - 1].closeTimeMs;
        const auto fundingHistoryStart = startTime > config.fundingLookbackMs
            ? startTime - config.fundingLookbackMs : 0;
        const auto fundingHistoryBegin = std::lower_bound(
            funding.begin(), funding.end(), fundingHistoryStart,
            [](const FundingEvent& event, std::int64_t time) {
                return event.timestampMs < time;
            });
        const auto fundingHistoryEnd = std::lower_bound(
            funding.begin(), funding.end(), startTime,
            [](const FundingEvent& event, std::int64_t time) {
                return event.timestampMs < time;
            });
        const auto fundingObservations = static_cast<std::size_t>(
            std::distance(fundingHistoryBegin, fundingHistoryEnd));
        if (fundingObservations < 3)
            return fail("insufficient_pre_oos_funding_history_for_grid_rr");
        double absoluteFundingRateSum = 0.0;
        for (auto it = fundingHistoryBegin; it != fundingHistoryEnd; ++it)
            absoluteFundingRateSum += std::abs(it->fundingRate);
        out.estimatedGridFundingCostRate =
            absoluteFundingRateSum / static_cast<double>(fundingObservations) *
            (config.estimatedHoldingHours / 8.0);
        if (!std::isfinite(out.estimatedGridFundingCostRate) ||
            out.estimatedGridFundingCostRate < 0.0)
            return fail("invalid_pre_oos_grid_funding_cost_estimate");

        const auto m15Prefix = prefix(m15, endTime);
        const auto h1Prefix = prefix(h1, endTime);
        const auto h4Prefix = prefix(h4, endTime);
        const auto minuteOos = minuteSlice(minuteBars, startTime, endTime);
        if (m15Prefix.candles.empty() || h1Prefix.candles.empty() ||
            h4Prefix.candles.empty() || minuteOos.candles.empty() ||
            minuteOos.candles.front().openTimeMs != startTime ||
            minuteOos.candles.back().closeTimeMs < endTime)
            return fail("oos_minute_or_multitimeframe_coverage_mismatch");
        for (std::size_t i = 1; i < minuteOos.candles.size(); ++i) {
            if (minuteOos.candles[i].openTimeMs -
                minuteOos.candles[i - 1].openTimeMs != 60000)
                return fail("oos_minute_series_has_gap_or_duplicate");
        }

        std::vector<FundingEvent> fundingOos;
        for (const auto& event : funding) {
            if (event.timestampMs >= startTime && event.timestampMs <= endTime)
                fundingOos.push_back(event);
        }

        auto generate = [&](bool matrix, bool sentiment) {
            auto strategy = config.base.strategy;
            strategy.useDecisionMatrix = matrix;
            strategy.signalsOnly = true;
            strategy.tradeStartTimeMs = 0;
            if (!sentiment) strategy.sentimentSeries.clear();
            return RegimeStrategyBacktest{}.run(
                m15Prefix, h1Prefix, h4Prefix, fundingOos, strategy);
        };
        const auto g0Signals = generate(false, false);
        const auto g1Signals = generate(true, false);
        const auto g2Signals = generate(true, true);
        if (!g0Signals.valid || !g1Signals.valid || !g2Signals.valid)
            return fail("one_or_more_group_signal_generators_failed");
        auto executionConfig = config.base;
        executionConfig.estimatedGridFundingCostRate = out.estimatedGridFundingCostRate;
        executionConfig.execution.initialEquity = config.base.execution.initialEquity;

        // Tune only on the pre-OOS training window. The selected grid settings
        // are then frozen and evaluated inside the complete trend+grid matrix.
        const auto trainingEndTime = m15.candles[config.trainBars - 1].closeTimeMs;
        const auto m15Training = prefix(m15, trainingEndTime);
        const auto h1Training = prefix(h1, trainingEndTime);
        const auto minuteTraining = minuteSlice(
            minuteBars, minuteBars.candles.front().openTimeMs, trainingEndTime);
        std::vector<market::Regime> trainingRegimes(
            g1Signals.regimes.begin(),
            g1Signals.regimes.begin() + static_cast<std::ptrdiff_t>(config.trainBars));
        std::vector<BacktestSignal> trainingTrendSignals(
            g1Signals.trendSignals.begin(),
            g1Signals.trendSignals.begin() + static_cast<std::ptrdiff_t>(config.trainBars));
        std::vector<FundingEvent> fundingTraining;
        for (const auto& event : funding)
            if (event.timestampMs <= trainingEndTime) fundingTraining.push_back(event);
        if (m15Training.candles.size() != config.trainBars ||
            trainingRegimes.size() != config.trainBars ||
            trainingTrendSignals.size() != config.trainBars ||
            minuteTraining.candles.empty() || h1Training.candles.empty())
            return fail("grid_tuning_training_window_alignment_failed");

        std::vector<GridCandidate> candidates;
        GridCandidate baseline{"baseline", config.base.bounds, config.base.grid};
        candidates.push_back(baseline);
        auto sixLevel = baseline;
        sixLevel.name = "six_intervals";
        sixLevel.grid.intervals = 6;
        candidates.push_back(sixLevel);
        auto longerBounds = baseline;
        longerBounds.name = "longer_72h_bounds";
        longerBounds.bounds.lookbackBars = 72;
        longerBounds.bounds.minimumHeightAtr = 2.5;
        longerBounds.grid.stopBufferAtr = 0.5;
        candidates.push_back(longerBounds);
        auto tighterBounds = baseline;
        tighterBounds.name = "shorter_36h_bounds";
        tighterBounds.bounds.lookbackBars = 36;
        tighterBounds.bounds.minimumHeightAtr = 2.0;
        tighterBounds.grid.intervals = 6;
        tighterBounds.grid.stopBufferAtr = 0.5;
        candidates.push_back(tighterBounds);

        GridCandidateScore selected;
        bool havePassingCandidate = false;
        for (const auto& candidate : candidates) {
            const auto score = scoreGridCandidate(
                candidate, minuteTraining, m15Training, h1Training,
                trainingRegimes, trainingTrendSignals, fundingTraining,
                executionConfig);
            if (score.passed &&
                (!havePassingCandidate ||
                 score.netPnl > selected.netPnl ||
                 (score.netPnl == selected.netPnl &&
                  score.profitFactor > selected.profitFactor))) {
                selected = score;
                havePassingCandidate = true;
            }
        }
        if (!havePassingCandidate) {
            selected.candidate = baseline;
            selected = scoreGridCandidate(
                baseline, minuteTraining, m15Training, h1Training,
                trainingRegimes, trainingTrendSignals, fundingTraining,
                executionConfig);
        }
        out.selectedGridCandidate = havePassingCandidate
            ? selected.candidate.name : "baseline_no_training_candidate_passed";
        out.gridCandidatePassedTrainingGate = havePassingCandidate;
        out.trainingGridTrades = selected.trades;
        out.trainingGridNetPnl = selected.netPnl;
        out.trainingGridProfitFactor = selected.profitFactor;

        auto tunedExecutionConfig = executionConfig;
        tunedExecutionConfig.bounds = selected.candidate.bounds;
        tunedExecutionConfig.grid = selected.candidate.grid;

        out.g0 = runGroup("G0_no_matrix", minuteOos, m15Prefix, h1Prefix,
            fundingOos, g0Signals, m15Prefix.candles, config.trainBars, config.testBars,
            folds, executionConfig);
        out.g1 = runGroup("G1_matrix", minuteOos, m15Prefix, h1Prefix,
            fundingOos, g1Signals, m15Prefix.candles, config.trainBars, config.testBars,
            folds, executionConfig);
        out.g2 = runGroup("G2_matrix_plus_sentiment", minuteOos, m15Prefix, h1Prefix,
            fundingOos, g2Signals, m15Prefix.candles, config.trainBars, config.testBars,
            folds, executionConfig);
        out.matrixGridTuned = runGroup("G4_matrix_grid_tuned", minuteOos,
            m15Prefix, h1Prefix, fundingOos, g1Signals, m15Prefix.candles,
            config.trainBars, config.testBars, folds, tunedExecutionConfig);
        out.sentimentGridTuned = runGroup("G5_matrix_sentiment_grid_tuned",
            minuteOos, m15Prefix, h1Prefix, fundingOos, g2Signals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            tunedExecutionConfig);

        // Paired G2 ablation: only Trend stops are delayed; grid, signals, costs,
        // account, risk limits and OOS folds remain identical.
        auto delayedStopExecution = executionConfig;
        delayedStopExecution.execution.trendStopActivationDelayMinutes = 240;
        out.trendStopDelay4h = runGroup("G3_matrix_sentiment_trend_stop_delay_4h",
            minuteOos, m15Prefix, h1Prefix, fundingOos, g2Signals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            delayedStopExecution);

        // Direction-isolated ablations: only one trend side receives the 4h delay.
        auto longOnlyDelayExecution = executionConfig;
        longOnlyDelayExecution.execution.trendLongStopActivationDelayMinutes = 240;
        longOnlyDelayExecution.execution.trendShortStopActivationDelayMinutes = 0;
        out.trendLongStopDelay4h = runGroup(
            "G6_matrix_sentiment_trend_long_stop_delay_4h",
            minuteOos, m15Prefix, h1Prefix, fundingOos, g2Signals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            longOnlyDelayExecution);

        auto shortOnlyDelayExecution = executionConfig;
        shortOnlyDelayExecution.execution.trendLongStopActivationDelayMinutes = 0;
        shortOnlyDelayExecution.execution.trendShortStopActivationDelayMinutes = 240;
        out.trendShortStopDelay4h = runGroup(
            "G7_matrix_sentiment_trend_short_stop_delay_4h",
            minuteOos, m15Prefix, h1Prefix, fundingOos, g2Signals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            shortOnlyDelayExecution);

        auto emergency15RExecution = delayedStopExecution;
        emergency15RExecution.execution.trendStopDelayEmergencyRiskMultiple = 1.5;
        out.trendStopDelayEmergency15R = runGroup(
            "G8_matrix_sentiment_trend_stop_delay_4h_emergency_15R",
            minuteOos, m15Prefix, h1Prefix, fundingOos, g2Signals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            emergency15RExecution);

        auto emergency20RExecution = delayedStopExecution;
        emergency20RExecution.execution.trendStopDelayEmergencyRiskMultiple = 2.0;
        out.trendStopDelayEmergency20R = runGroup(
            "G9_matrix_sentiment_trend_stop_delay_4h_emergency_20R",
            minuteOos, m15Prefix, h1Prefix, fundingOos, g2Signals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            emergency20RExecution);

        if (!out.g0.valid || !out.g1.valid || !out.g2.valid ||
            !out.matrixGridTuned.valid || !out.sentimentGridTuned.valid ||
            !out.trendStopDelay4h.valid || !out.trendLongStopDelay4h.valid ||
            !out.trendShortStopDelay4h.valid || !out.trendStopDelayEmergency15R.valid ||
            !out.trendStopDelayEmergency20R.valid) {
            out.valid = false;
            out.error = "shared_group_failure";
            if (!out.g0.valid) out.error += ";G0=" + out.g0.error;
            if (!out.g1.valid) out.error += ";G1=" + out.g1.error;
            if (!out.g2.valid) out.error += ";G2=" + out.g2.error;
            if (!out.matrixGridTuned.valid)
                out.error += ";G4=" + out.matrixGridTuned.error;
            if (!out.sentimentGridTuned.valid)
                out.error += ";G5=" + out.sentimentGridTuned.error;
            if (!out.trendStopDelay4h.valid)
                out.error += ";G3_DELAY4H=" + out.trendStopDelay4h.error;
            if (!out.trendLongStopDelay4h.valid)
                out.error += ";G6_LONG_DELAY4H=" + out.trendLongStopDelay4h.error;
            if (!out.trendShortStopDelay4h.valid)
                out.error += ";G7_SHORT_DELAY4H=" + out.trendShortStopDelay4h.error;
            if (!out.trendStopDelayEmergency15R.valid)
                out.error += ";G8_EMERGENCY_15R=" + out.trendStopDelayEmergency15R.error;
            if (!out.trendStopDelayEmergency20R.valid)
                out.error += ";G9_EMERGENCY_20R=" + out.trendStopDelayEmergency20R.error;
            return out;
        }

        out.folds = folds;
        out.oosStartTimeMs = startTime;
        out.oosEndTimeMs = endTime;
        out.valid = true;
        return out;
    }
};

} // namespace research
