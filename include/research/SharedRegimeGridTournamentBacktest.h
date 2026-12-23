#pragma once

#include "research/SharedRegimeGridPortfolioBacktest.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace research {

struct SharedRegimeGridTournamentConfig {
    // Six months of causal warm-up followed by 30 consecutive 30-day OOS folds.
    std::size_t trainBars = 6U * 30U * 96U;
    std::size_t testBars = 30U * 96U;
    std::size_t maxFolds = 30;
    // Optional fixed OOS start index for untouched forward validation. Zero
    // preserves the original trainBars-based 30-fold research window.
    std::size_t oosStartIndexOverride = 0;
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
    std::vector<RangeGridScheduledPlan> gridSchedule;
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
    SharedRegimeGridTournamentGroup noLongEntries;
    SharedRegimeGridTournamentGroup noShortEntries;
    SharedRegimeGridTournamentGroup pullbackOnly;
    SharedRegimeGridTournamentGroup breakoutOnly;
    SharedRegimeGridTournamentGroup combinedOnly;
    SharedRegimeGridTournamentGroup longPullbackShortBreakout;
    SharedRegimeGridTournamentGroup longBreakoutShortPullback;
    SharedRegimeGridTournamentGroup breakoutOnlyStopDelay4h;
    SharedRegimeGridTournamentGroup breakoutOnlyStopDelay4hEmergency15R;
    SharedRegimeGridTournamentGroup breakoutOnlyStopDelay4hEmergency20R;
    SharedRegimeGridTournamentGroup breakoutRetestOnly;
    SharedRegimeGridTournamentGroup breakoutRetestOnlyStopDelay4h;
    SharedRegimeGridTournamentGroup longBreakoutRetestShortBreakout;
    SharedRegimeGridTournamentGroup longBreakoutShortBreakoutRetest;
    SharedRegimeGridTournamentGroup breakoutOnlyTrail1RLock05R;
    SharedRegimeGridTournamentGroup breakoutOnlyTrail1RLock075R;
    SharedRegimeGridTournamentGroup breakoutLongTrail1RLock05R;
    SharedRegimeGridTournamentGroup breakoutShortTrail1RLock05R;
    SharedRegimeGridTournamentGroup breakoutLongTrail2RLock1R;
    SharedRegimeGridTournamentGroup breakoutShortTrail2RLock1R;
    SharedRegimeGridTournamentGroup breakoutBothTrail2RLock1R;
    SharedRegimeGridTournamentGroup breakoutBothTrail3RLock15R;
    SharedRegimeGridTournamentGroup sparrowLongSwap;
    SharedRegimeGridTournamentGroup strategy001LongSwap;
    SharedRegimeGridTournamentGroup strategy001Roi2Stop10;
    SharedRegimeGridTournamentGroup strategy001Roi1Stop5;
    SharedRegimeGridTournamentGroup strategy001Roi2Stop5;
    SharedRegimeGridTournamentGroup strategy001Roi3Stop10;
    SharedRegimeGridTournamentGroup strategy001Reject4hRange;
    SharedRegimeGridTournamentGroup breakoutShortOnly;
    SharedRegimeGridTournamentGroup breakoutShortOnlyCostStress15x;
    SharedRegimeGridTournamentGroup strategy001RejectRangeAndUpImpulse;
    SharedRegimeGridTournamentGroup remainingRegimeLong;
    SharedRegimeGridTournamentGroup g39SwingStructureGrid;
    std::string selectedGridCandidate;
    bool gridCandidatePassedTrainingGate = false;
    std::size_t trainingGridTrades = 0;
    double trainingGridNetPnl = 0.0;
    double trainingGridProfitFactor = 0.0;
    std::size_t trainingGridCandidateCount = 0;
    bool trainingGridScoredIndependently = false;
    std::size_t selectedGridLookbackBars = 0;
    double selectedGridMinimumHeightAtr = 0.0;
    double selectedGridStopBufferAtr = 0.0;
    std::size_t selectedGridIntervals = 0;
    double trainingGridMaxDrawdown = 0.0;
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
        const market::KlineSeries& minuteHistory,
        const market::KlineSeries& m15,
        const market::KlineSeries& h1,
        const std::vector<FundingEvent>& fundingOos,
        const RegimeStrategyBacktestResult& generated,
        const std::vector<market::Candle>& m15Candles,
        std::size_t trainBars,
        std::size_t testBars,
        std::size_t folds,
        SharedRegimeGridPortfolioBacktestConfig config,
        bool useSparrowLongSwap = false,
        bool useStrategy001LongSwap = false,
        bool useUnknownRegimeLong = false,
        bool useSwingStructureBounds = false) {
        SharedRegimeGridTournamentGroup out;
        out.name = name;
        config.useSwingStructureBounds = useSwingStructureBounds;
        out.initialEquity = config.execution.initialEquity;
        out.finalEquity = out.initialEquity;
        if (!generated.valid || generated.regimes.size() != m15.candles.size() ||
            generated.trendSignals.size() != m15.candles.size() ||
            minuteOos.candles.empty()) {
            out.error = "invalid_precomputed_group_signals";
            return out;
        }

        const auto replay = useStrategy001LongSwap
            ? SharedRegimeGridPortfolioBacktest{}.runStrategy001LongSwap(
                minuteOos, minuteHistory, m15, h1, generated.regimes,
                generated.trendSignals, fundingOos, config)
            : (useSparrowLongSwap
                ? SharedRegimeGridPortfolioBacktest{}.runSparrowLongSwap(
                    minuteOos, minuteHistory, m15, h1, generated.regimes,
                    generated.trendSignals, fundingOos, config)
                : SharedRegimeGridPortfolioBacktest{}.runPrepared(
                    minuteOos, m15, h1, generated.regimes, generated.trendSignals,
                    fundingOos, config, {}, {},
                    useUnknownRegimeLong ? generated.unknownLongSignals
                                         : std::vector<BacktestSignal>{}));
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
        out.gridSchedule = replay.gridSchedule;
        out.foldLedger.resize(folds);
        out.folds = folds;

        const auto firstOos = std::lower_bound(
            m15Candles.begin(), m15Candles.end(), minuteOos.candles.front().openTimeMs,
            [](const market::Candle& candle, std::int64_t time) {
                return candle.openTimeMs < time;
            });
        if (firstOos == m15Candles.end() ||
            firstOos->openTimeMs != minuteOos.candles.front().openTimeMs) {
            out.error = "oos_fold_start_not_aligned_to_15m";
            return out;
        }
        const std::size_t firstOosIndex = static_cast<std::size_t>(
            std::distance(m15Candles.begin(), firstOos));
        if (firstOosIndex < trainBars ||
            firstOosIndex + folds * testBars > m15Candles.size()) {
            out.error = "oos_fold_window_overlaps_training_or_exceeds_history";
            return out;
        }
        for (std::size_t i = 0; i < folds; ++i) {
            const std::size_t first = firstOosIndex + i * testBars;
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
        double maxDrawdown = 0.0;
        std::array<double, 3> segmentNetPnl{{0.0, 0.0, 0.0}};
        bool passed = false;
    };

    static GridCandidateScore scoreGridCandidate(
        const GridCandidate& candidate,
        const market::KlineSeries& minuteTraining,
        const market::KlineSeries& m15Training,
        const market::KlineSeries& h1Training,
        const std::vector<market::Regime>& regimes,
        const std::vector<FundingEvent>& fundingTraining,
        SharedRegimeGridPortfolioBacktestConfig config) {
        GridCandidateScore score;
        score.candidate = candidate;
        config.bounds = candidate.bounds;
        config.grid = candidate.grid;
        // Isolated grid account: preserve causal regime gating but prevent
        // trend orders from consuming margin, risk budget, or execution capacity.
        const std::vector<BacktestSignal> noTrendSignals(regimes.size());
        const auto replay = SharedRegimeGridPortfolioBacktest{}.runPrepared(
            minuteTraining, m15Training, h1Training, regimes, noTrendSignals,
            fundingTraining, config);
        if (!replay.valid) return score;
        score.maxDrawdown = replay.portfolio.execution.maxDrawdown;
        const std::size_t firstBoundary = m15Training.candles.size() / 3;
        const std::size_t secondBoundary = (m15Training.candles.size() * 2) / 3;
        const auto firstBoundaryTime = m15Training.candles[firstBoundary].openTimeMs;
        const auto secondBoundaryTime = m15Training.candles[secondBoundary].openTimeMs;
        for (const auto& trade : replay.portfolio.execution.trades) {
            if (trade.sleeve != SharedPortfolioSleeve::DynamicGrid) continue;
            ++score.trades;
            score.netPnl += trade.netPnl;
            if (trade.exitBar < minuteTraining.candles.size()) {
                const auto exitTime = minuteTraining.candles[trade.exitBar].openTimeMs;
                const std::size_t segment = exitTime < firstBoundaryTime ? 0U
                    : (exitTime < secondBoundaryTime ? 1U : 2U);
                score.segmentNetPnl[segment] += trade.netPnl;
            }
            if (trade.netPnl > 0.0) score.winningNet += trade.netPnl;
            else if (trade.netPnl < 0.0) score.losingNet += -trade.netPnl;
        }
        score.profitFactor = score.losingNet > 0.0
            ? score.winningNet / score.losingNet
            : (score.winningNet > 0.0
                ? std::numeric_limits<double>::infinity() : 0.0);
        // A candidate is eligible for OOS promotion only if its training
        // ledger contains enough observations and is net-profitable after costs.
        const auto profitableSegments = static_cast<std::size_t>(
            (score.segmentNetPnl[0] > 0.0) +
            (score.segmentNetPnl[1] > 0.0) +
            (score.segmentNetPnl[2] > 0.0));
        score.passed = score.trades >= 30 && score.netPnl > 0.0 &&
                       score.profitFactor > 1.1 && profitableSegments >= 2 &&
                       score.maxDrawdown < 0.15;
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
            m15.candles.size() < config.trainBars)
            return fail("invalid_or_insufficient_tournament_input");

        for (std::size_t i = 0; i < funding.size(); ++i) {
            if (funding[i].timestampMs <= 0 ||
                !std::isfinite(funding[i].markPrice) || funding[i].markPrice <= 0.0 ||
                !std::isfinite(funding[i].fundingRate) ||
                (i && funding[i].timestampMs <= funding[i - 1].timestampMs))
                return fail("invalid_or_unordered_tournament_funding");
        }

        const std::size_t oosStartIndex = config.oosStartIndexOverride > 0
            ? config.oosStartIndexOverride : config.trainBars;
        if (oosStartIndex < config.trainBars ||
            oosStartIndex >= m15.candles.size() ||
            m15.candles.size() - oosStartIndex < config.testBars)
            return fail("invalid_or_insufficient_oos_start_override");
        const std::size_t folds = std::min(
            config.maxFolds,
            (m15.candles.size() - oosStartIndex) / config.testBars);
        if (folds == 0) return fail("no_complete_oos_folds");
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
        auto generateEntryMode = [&](TrendEntryMode mode) {
            auto strategy = config.base.strategy;
            strategy.useDecisionMatrix = true;
            strategy.signalsOnly = true;
            strategy.tradeStartTimeMs = 0;
            strategy.forceTrendEntryModeOverride = true;
            strategy.trend.entryMode = mode;
            strategy.sentimentSeries.clear();
            return RegimeStrategyBacktest{}.run(
                m15Prefix, h1Prefix, h4Prefix, fundingOos, strategy);
        };
        const auto pullbackSignals = generateEntryMode(TrendEntryMode::PullbackOnly);
        const auto breakoutSignals = generateEntryMode(TrendEntryMode::BreakoutOnly);
        const auto breakoutRetestSignals = generateEntryMode(TrendEntryMode::BreakoutRetestOnly);
        const auto combinedSignals = generateEntryMode(TrendEntryMode::Combined);
        auto generateDirectionalEntryModes = [&](TrendEntryMode longMode,
                                                  TrendEntryMode shortMode) {
            auto strategy = config.base.strategy;
            strategy.useDecisionMatrix = true;
            strategy.signalsOnly = true;
            strategy.tradeStartTimeMs = 0;
            strategy.forceTrendEntryModeByDirection = true;
            strategy.longTrendEntryMode = longMode;
            strategy.shortTrendEntryMode = shortMode;
            strategy.sentimentSeries.clear();
            return RegimeStrategyBacktest{}.run(
                m15Prefix, h1Prefix, h4Prefix, fundingOos, strategy);
        };
        const auto longPullbackShortBreakoutSignals =
            generateDirectionalEntryModes(TrendEntryMode::PullbackOnly,
                                          TrendEntryMode::BreakoutOnly);
        const auto longBreakoutShortPullbackSignals =
            generateDirectionalEntryModes(TrendEntryMode::BreakoutOnly,
                                          TrendEntryMode::PullbackOnly);
        const auto longBreakoutRetestShortBreakoutSignals =
            generateDirectionalEntryModes(TrendEntryMode::BreakoutRetestOnly,
                                          TrendEntryMode::BreakoutOnly);
        const auto longBreakoutShortBreakoutRetestSignals =
            generateDirectionalEntryModes(TrendEntryMode::BreakoutOnly,
                                          TrendEntryMode::BreakoutRetestOnly);
        if (!g0Signals.valid || !g1Signals.valid || !g2Signals.valid ||
            !pullbackSignals.valid || !breakoutSignals.valid ||
            !breakoutRetestSignals.valid || !combinedSignals.valid ||
            !longPullbackShortBreakoutSignals.valid ||
            !longBreakoutShortPullbackSignals.valid ||
            !longBreakoutRetestShortBreakoutSignals.valid ||
            !longBreakoutShortBreakoutRetestSignals.valid)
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
        std::vector<FundingEvent> fundingTraining;
        for (const auto& event : funding)
            if (event.timestampMs <= trainingEndTime) fundingTraining.push_back(event);
        if (m15Training.candles.size() != config.trainBars ||
            trainingRegimes.size() != config.trainBars ||
            minuteTraining.candles.empty() || h1Training.candles.empty())
            return fail("grid_tuning_training_window_alignment_failed");

        const GridCandidate baseline{"baseline", config.base.bounds, config.base.grid};
        // The default configuration is also represented in the factorial sweep.
        // All candidate evaluation remains training-only; OOS uses the frozen winner.
        // Fixed 5 x 4 x 4 x 5 factorial tournament (400 candidates).
        // Sizing, fees, slippage, funding model, RR hurdle, ATR period,
        // risk cap and leverage remain frozen for every candidate.
        const std::size_t lookbacks[] = {24, 36, 48, 72, 96};
        const double minimumHeights[] = {1.5, 2.0, 2.5, 3.0};
        const double stopBuffers[] = {0.25, 0.5, 0.75, 1.0};
        const std::size_t intervalCounts[] = {4, 6, 8, 10, 12};
        std::vector<GridCandidate> candidates;
        candidates.reserve(400);
        for (const auto lookback : lookbacks) {
            for (const auto minimumHeight : minimumHeights) {
                for (const auto stopBuffer : stopBuffers) {
                    for (const auto intervals : intervalCounts) {
                        GridCandidate candidate{
                            "lb" + std::to_string(lookback) +
                            "_mh" + std::to_string(minimumHeight) +
                            "_sb" + std::to_string(stopBuffer) +
                            "_n" + std::to_string(intervals),
                            config.base.bounds, config.base.grid};
                        candidate.bounds.lookbackBars = lookback;
                        candidate.bounds.minimumHeightAtr = minimumHeight;
                        candidate.grid.minimumHeightAtr = minimumHeight;
                        candidate.grid.stopBufferAtr = stopBuffer;
                        candidate.grid.intervals = intervals;
                        candidates.push_back(std::move(candidate));
                    }
                }
            }
        }

        GridCandidateScore selected;
        bool havePassingCandidate = false;
        for (const auto& candidate : candidates) {
            const auto score = scoreGridCandidate(
                candidate, minuteTraining, m15Training, h1Training,
                trainingRegimes, fundingTraining,
                executionConfig);
            if (score.passed &&
                (!havePassingCandidate ||
                 (score.netPnl - config.base.execution.initialEquity *
                      score.maxDrawdown * 0.5) >
                  (selected.netPnl - config.base.execution.initialEquity *
                      selected.maxDrawdown * 0.5) ||
                 ((score.netPnl - config.base.execution.initialEquity *
                       score.maxDrawdown * 0.5) ==
                  (selected.netPnl - config.base.execution.initialEquity *
                       selected.maxDrawdown * 0.5) &&
                  score.profitFactor > selected.profitFactor))) {
                selected = score;
                havePassingCandidate = true;
            }
        }
        if (!havePassingCandidate) {
            selected.candidate = baseline;
            selected = scoreGridCandidate(
                baseline, minuteTraining, m15Training, h1Training,
                trainingRegimes, fundingTraining,
                executionConfig);
        }
        out.selectedGridCandidate = havePassingCandidate
            ? selected.candidate.name : "baseline_no_training_candidate_passed";
        out.gridCandidatePassedTrainingGate = havePassingCandidate;
        out.trainingGridTrades = selected.trades;
        out.trainingGridNetPnl = selected.netPnl;
        out.trainingGridProfitFactor = selected.profitFactor;
        out.trainingGridCandidateCount = candidates.size();
        out.trainingGridScoredIndependently = true;
        out.selectedGridLookbackBars = selected.candidate.bounds.lookbackBars;
        out.selectedGridMinimumHeightAtr = selected.candidate.bounds.minimumHeightAtr;
        out.selectedGridStopBufferAtr = selected.candidate.grid.stopBufferAtr;
        out.selectedGridIntervals = selected.candidate.grid.intervals;
        out.trainingGridMaxDrawdown = selected.maxDrawdown;

        auto tunedExecutionConfig = executionConfig;
        tunedExecutionConfig.bounds = selected.candidate.bounds;
        tunedExecutionConfig.grid = selected.candidate.grid;

        out.g0 = runGroup("G0_no_matrix", minuteOos, minuteBars, m15Prefix, h1Prefix,
            fundingOos, g0Signals, m15Prefix.candles, config.trainBars, config.testBars,
            folds, executionConfig);
        out.g1 = runGroup("G1_matrix", minuteOos, minuteBars, m15Prefix, h1Prefix,
            fundingOos, g1Signals, m15Prefix.candles, config.trainBars, config.testBars,
            folds, executionConfig);
        out.g2 = runGroup("G2_matrix_plus_sentiment", minuteOos, minuteBars, m15Prefix, h1Prefix,
            fundingOos, g2Signals, m15Prefix.candles, config.trainBars, config.testBars,
            folds, executionConfig);
        out.matrixGridTuned = runGroup("G4_matrix_grid_tuned", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, g1Signals, m15Prefix.candles,
            config.trainBars, config.testBars, folds, tunedExecutionConfig);
        out.sentimentGridTuned = runGroup("G5_matrix_sentiment_grid_tuned",
            minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, g2Signals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            tunedExecutionConfig);

        // Direction ablations: preserve the exact G1 regime stream, grid,
        // execution costs and risk limits; remove only one trend direction.
        auto noLongSignals = g1Signals;
        auto noShortSignals = g1Signals;
        for (std::size_t i = 0; i < g1Signals.regimes.size(); ++i) {
            if (g1Signals.regimes[i] == market::Regime::Uptrend)
                noLongSignals.trendSignals[i] = BacktestSignal{};
            if (g1Signals.regimes[i] == market::Regime::Downtrend)
                noShortSignals.trendSignals[i] = BacktestSignal{};
        }
        out.noLongEntries = runGroup("G6_matrix_no_longs", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, noLongSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig);
        out.noShortEntries = runGroup("G7_matrix_no_shorts", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, noShortSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig);
        // G8-G10 hold the matrix regime stream and allowEntry/risk gates constant,
        // but force one entry mode for every eligible trend-regime bar. Long and
        // short signals remain enabled in all three groups.
        out.pullbackOnly = runGroup("G8_matrix_pullback_only", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, pullbackSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig);
        out.breakoutOnly = runGroup("G9_matrix_breakout_only", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig);
        out.combinedOnly = runGroup("G10_matrix_combined_only", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, combinedSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig);
        // G11/G12 keep both directions enabled but allow separate entry modes
        // for uptrend longs and downtrend shorts.
        out.longPullbackShortBreakout = runGroup(
            "G11_long_pullback_short_breakout", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, longPullbackShortBreakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig);
        out.longBreakoutShortPullback = runGroup(
            "G12_long_breakout_short_pullback", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, longBreakoutShortPullbackSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig);

        // G13-G15 reuse the exact G9 breakout-only signals. Only Trend stop
        // handling changes; the matrix gate, grid, costs, and OOS folds stay fixed.
        auto breakoutDelayExecution = executionConfig;
        breakoutDelayExecution.execution.trendStopActivationDelayMinutes = 240;
        out.breakoutOnlyStopDelay4h = runGroup(
            "G13_breakout_only_stop_delay_4h", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            breakoutDelayExecution);

        auto breakoutDelayEmergency15R = breakoutDelayExecution;
        breakoutDelayEmergency15R.execution.trendStopDelayEmergencyRiskMultiple = 1.5;
        out.breakoutOnlyStopDelay4hEmergency15R = runGroup(
            "G14_breakout_only_stop_delay_4h_emergency_15R", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            breakoutDelayEmergency15R);

        auto breakoutDelayEmergency20R = breakoutDelayExecution;
        breakoutDelayEmergency20R.execution.trendStopDelayEmergencyRiskMultiple = 2.0;
        out.breakoutOnlyStopDelay4hEmergency20R = runGroup(
            "G15_breakout_only_stop_delay_4h_emergency_20R", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            breakoutDelayEmergency20R);

        out.breakoutRetestOnly = runGroup(
            "G16_breakout_retest_only", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutRetestSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig);

        auto breakoutRetestDelay = executionConfig;
        breakoutRetestDelay.execution.trendStopActivationDelayMinutes = 240;
        out.breakoutRetestOnlyStopDelay4h = runGroup(
            "G17_breakout_retest_only_stop_delay_4h", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutRetestSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            breakoutRetestDelay);

        out.longBreakoutRetestShortBreakout = runGroup(
            "G18_long_breakout_retest_short_breakout", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, longBreakoutRetestShortBreakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig);

        out.longBreakoutShortBreakoutRetest = runGroup(
            "G19_long_breakout_short_breakout_retest", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, longBreakoutShortBreakoutRetestSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig);

        auto breakoutTrail05 = executionConfig;
        breakoutTrail05.execution.trendTrailingActivationR = 1.0;
        breakoutTrail05.execution.trendTrailingDistanceR = 0.5;
        out.breakoutOnlyTrail1RLock05R = runGroup(
            "G20_breakout_only_trail_1R_lock_05R", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            breakoutTrail05);

        auto breakoutTrail075 = executionConfig;
        breakoutTrail075.execution.trendTrailingActivationR = 1.0;
        breakoutTrail075.execution.trendTrailingDistanceR = 0.75;
        out.breakoutOnlyTrail1RLock075R = runGroup(
            "G21_breakout_only_trail_1R_lock_075R", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            breakoutTrail075);

        auto longTrail1R = executionConfig;
        longTrail1R.execution.trendTrailingLongActivationR = 1.0;
        longTrail1R.execution.trendTrailingLongDistanceR = 0.5;
        out.breakoutLongTrail1RLock05R = runGroup(
            "G22_breakout_long_trail_1R_lock_05R", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            longTrail1R);

        auto shortTrail1R = executionConfig;
        shortTrail1R.execution.trendTrailingShortActivationR = 1.0;
        shortTrail1R.execution.trendTrailingShortDistanceR = 0.5;
        out.breakoutShortTrail1RLock05R = runGroup(
            "G23_breakout_short_trail_1R_lock_05R", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            shortTrail1R);

        auto longTrail2R = executionConfig;
        longTrail2R.execution.trendTrailingLongActivationR = 2.0;
        longTrail2R.execution.trendTrailingLongDistanceR = 1.0;
        out.breakoutLongTrail2RLock1R = runGroup(
            "G24_breakout_long_trail_2R_lock_1R", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            longTrail2R);

        auto shortTrail2R = executionConfig;
        shortTrail2R.execution.trendTrailingShortActivationR = 2.0;
        shortTrail2R.execution.trendTrailingShortDistanceR = 1.0;
        out.breakoutShortTrail2RLock1R = runGroup(
            "G25_breakout_short_trail_2R_lock_1R", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            shortTrail2R);

        auto bothTrail2R = executionConfig;
        bothTrail2R.execution.trendTrailingLongActivationR = 2.0;
        bothTrail2R.execution.trendTrailingLongDistanceR = 1.0;
        bothTrail2R.execution.trendTrailingShortActivationR = 2.0;
        bothTrail2R.execution.trendTrailingShortDistanceR = 1.0;
        out.breakoutBothTrail2RLock1R = runGroup(
            "G26_breakout_both_trail_2R_lock_1R", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            bothTrail2R);

        auto bothTrail3R = executionConfig;
        bothTrail3R.execution.trendTrailingLongActivationR = 3.0;
        bothTrail3R.execution.trendTrailingLongDistanceR = 1.5;
        bothTrail3R.execution.trendTrailingShortActivationR = 3.0;
        bothTrail3R.execution.trendTrailingShortDistanceR = 1.5;
        out.breakoutBothTrail3RLock15R = runGroup(
            "G27_breakout_both_trail_3R_lock_15R", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            bothTrail3R);

        // Only the long engine changes here. Original short signals, grid
        // schedule, shared capital, costs, funding and OOS folds stay fixed.
        out.sparrowLongSwap = runGroup(
            "G28_sparrow_long_original_short_original_grid", minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig, true);

        // G29 uses the full official Strategy001 signal/ROI/stoploss rules.
        // Execution remains an explicitly labeled next-1m market adaptation.
        out.strategy001LongSwap = runGroup(
            "G29_strategy001_full_rules_original_short_original_grid",
            minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig, false, true);

        auto strategy001Roi2 = executionConfig;
        strategy001Roi2.strategy001.roi60 = 0.02;
        out.strategy001Roi2Stop10 = runGroup(
            "G30_strategy001_roi2_stop10", minuteOos, minuteBars,
            m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            strategy001Roi2, false, true);

        auto strategy001Stop5 = executionConfig;
        strategy001Stop5.strategy001.stoplossFraction = 0.05;
        out.strategy001Roi1Stop5 = runGroup(
            "G31_strategy001_roi1_stop5", minuteOos, minuteBars,
            m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            strategy001Stop5, false, true);

        auto strategy001Roi2Stop5 = strategy001Roi2;
        strategy001Roi2Stop5.strategy001.stoplossFraction = 0.05;
        out.strategy001Roi2Stop5 = runGroup(
            "G32_strategy001_roi2_stop5", minuteOos, minuteBars,
            m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            strategy001Roi2Stop5, false, true);

        auto strategy001Roi3 = executionConfig;
        strategy001Roi3.strategy001.roi60 = 0.03;
        out.strategy001Roi3Stop10 = runGroup(
            "G33_strategy001_roi3_stop10", minuteOos, minuteBars,
            m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            strategy001Roi3, false, true);

        // G34 tests one causal structural gate only: skip Strategy001 long
        // entries when the last completed 4h regime is classified as range.
        auto strategy001No4hRange = executionConfig;
        strategy001No4hRange.strategy001RejectFourHourRangeEntries = true;
        out.strategy001Reject4hRange = runGroup(
            "G34_strategy001_reject_4h_range_entries",
            minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            strategy001No4hRange, false, true);

        // Exact G9 signal-stream control: keep its breakout shorts and grid,
        // remove only the uptrend/long entries. This isolates the value of
        // adding a Sparrow long sleeve against the same short opportunities.
        auto breakoutShortOnlySignals = breakoutSignals;
        for (std::size_t i = 0; i < breakoutShortOnlySignals.regimes.size(); ++i)
            if (breakoutShortOnlySignals.regimes[i] == market::Regime::Uptrend)
                breakoutShortOnlySignals.trendSignals[i] = BacktestSignal{};
        out.breakoutShortOnly = runGroup(
            "G35_g9_breakout_short_only_original_grid",
            minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos,
            breakoutShortOnlySignals, m15Prefix.candles,
            config.trainBars, config.testBars, folds, executionConfig);

        // G37 is a cost-robustness stress test, not a parameter optimization:
        // freeze G35 signals/grid/position logic and increase both taker fees
        // and execution slippage by 50%.
        auto shortOnlyCostStress15x = executionConfig;
        shortOnlyCostStress15x.execution.takerFeeRate *= 1.5;
        shortOnlyCostStress15x.execution.slippageBps *= 1.5;
        out.breakoutShortOnlyCostStress15x = runGroup(
            "G37_g35_short_only_cost_stress_1p5x",
            minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos,
            breakoutShortOnlySignals, m15Prefix.candles,
            config.trainBars, config.testBars, folds, shortOnlyCostStress15x);

        // G36 tests whether the additional up-impulse filter prevents late
        // momentum-chasing entries after the range-only gate is applied.
        auto strategy001NoRangeOrUpImpulse = executionConfig;
        strategy001NoRangeOrUpImpulse.strategy001RejectFourHourRangeEntries = true;
        strategy001NoRangeOrUpImpulse.strategy001RejectFourHourUpImpulseEntries = true;
        out.strategy001RejectRangeAndUpImpulse = runGroup(
            "G36_strategy001_reject_4h_range_and_up_impulse",
            minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            strategy001NoRangeOrUpImpulse, false, true);

        // G38 keeps G9's original downtrend shorts and range grid untouched.
        // It adds only baseline trend-Long candidates during Unknown/residual
        // regime bars; all fills still share the same 1m account and risk cap.
        out.remainingRegimeLong = runGroup(
            "G38_remaining_regime_long_original_short_original_grid",
            minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos, breakoutSignals,
            m15Prefix.candles, config.trainBars, config.testBars, folds,
            executionConfig, false, false, true);

        // G39 isolates the new support/resistance mechanism. It keeps the G9
        // short stream and all shared-account controls, replacing only the
        // original rolling-extreme bounds estimator with confirmed swing clusters.
        out.g39SwingStructureGrid = runGroup(
            "G39_g9_shorts_swing_structure_dynamic_grid",
            minuteOos, minuteBars, m15Prefix, h1Prefix, fundingOos,
            breakoutShortOnlySignals, m15Prefix.candles,
            config.trainBars, config.testBars, folds,
            executionConfig, false, false, false, true);

        if (!out.g0.valid || !out.g1.valid || !out.g2.valid ||
            !out.matrixGridTuned.valid || !out.sentimentGridTuned.valid ||
            !out.noLongEntries.valid || !out.noShortEntries.valid ||
            !out.pullbackOnly.valid || !out.breakoutOnly.valid || !out.combinedOnly.valid ||
            !out.longPullbackShortBreakout.valid ||
            !out.longBreakoutShortPullback.valid ||
            !out.breakoutOnlyStopDelay4h.valid ||
            !out.breakoutOnlyStopDelay4hEmergency15R.valid ||
            !out.breakoutOnlyStopDelay4hEmergency20R.valid ||
            !out.breakoutRetestOnly.valid ||
            !out.breakoutRetestOnlyStopDelay4h.valid ||
            !out.longBreakoutRetestShortBreakout.valid ||
            !out.longBreakoutShortBreakoutRetest.valid ||
            !out.breakoutOnlyTrail1RLock05R.valid ||
            !out.breakoutOnlyTrail1RLock075R.valid ||
            !out.breakoutLongTrail1RLock05R.valid ||
            !out.breakoutShortTrail1RLock05R.valid ||
            !out.breakoutLongTrail2RLock1R.valid ||
            !out.breakoutShortTrail2RLock1R.valid ||
            !out.breakoutBothTrail2RLock1R.valid ||
            !out.breakoutBothTrail3RLock15R.valid ||
            !out.sparrowLongSwap.valid || !out.strategy001LongSwap.valid ||
            !out.strategy001Roi2Stop10.valid || !out.strategy001Roi1Stop5.valid ||
            !out.strategy001Roi2Stop5.valid || !out.strategy001Roi3Stop10.valid ||
            !out.strategy001Reject4hRange.valid ||
            !out.breakoutShortOnly.valid ||
            !out.breakoutShortOnlyCostStress15x.valid ||
            !out.strategy001RejectRangeAndUpImpulse.valid ||
            !out.remainingRegimeLong.valid || !out.g39SwingStructureGrid.valid) {
            out.valid = false;
            out.error = "shared_group_failure";
            if (!out.g0.valid) out.error += ";G0=" + out.g0.error;
            if (!out.g1.valid) out.error += ";G1=" + out.g1.error;
            if (!out.g2.valid) out.error += ";G2=" + out.g2.error;
            if (!out.matrixGridTuned.valid)
                out.error += ";G4=" + out.matrixGridTuned.error;
            if (!out.sentimentGridTuned.valid)
                out.error += ";G5=" + out.sentimentGridTuned.error;
            if (!out.noLongEntries.valid)
                out.error += ";G6=" + out.noLongEntries.error;
            if (!out.noShortEntries.valid)
                out.error += ";G7=" + out.noShortEntries.error;
            if (!out.pullbackOnly.valid)
                out.error += ";G8=" + out.pullbackOnly.error;
            if (!out.breakoutOnly.valid)
                out.error += ";G9=" + out.breakoutOnly.error;
            if (!out.combinedOnly.valid)
                out.error += ";G10=" + out.combinedOnly.error;
            if (!out.longPullbackShortBreakout.valid)
                out.error += ";G11=" + out.longPullbackShortBreakout.error;
            if (!out.longBreakoutShortPullback.valid)
                out.error += ";G12=" + out.longBreakoutShortPullback.error;
            if (!out.breakoutOnlyStopDelay4h.valid)
                out.error += ";G13=" + out.breakoutOnlyStopDelay4h.error;
            if (!out.breakoutOnlyStopDelay4hEmergency15R.valid)
                out.error += ";G14=" + out.breakoutOnlyStopDelay4hEmergency15R.error;
            if (!out.breakoutOnlyStopDelay4hEmergency20R.valid)
                out.error += ";G15=" + out.breakoutOnlyStopDelay4hEmergency20R.error;
            if (!out.breakoutRetestOnly.valid)
                out.error += ";G16=" + out.breakoutRetestOnly.error;
            if (!out.breakoutRetestOnlyStopDelay4h.valid)
                out.error += ";G17=" + out.breakoutRetestOnlyStopDelay4h.error;
            if (!out.longBreakoutRetestShortBreakout.valid)
                out.error += ";G18=" + out.longBreakoutRetestShortBreakout.error;
            if (!out.longBreakoutShortBreakoutRetest.valid)
                out.error += ";G19=" + out.longBreakoutShortBreakoutRetest.error;
            if (!out.breakoutOnlyTrail1RLock05R.valid)
                out.error += ";G20=" + out.breakoutOnlyTrail1RLock05R.error;
            if (!out.breakoutOnlyTrail1RLock075R.valid)
                out.error += ";G21=" + out.breakoutOnlyTrail1RLock075R.error;
            if (!out.breakoutLongTrail1RLock05R.valid)
                out.error += ";G22=" + out.breakoutLongTrail1RLock05R.error;
            if (!out.breakoutShortTrail1RLock05R.valid)
                out.error += ";G23=" + out.breakoutShortTrail1RLock05R.error;
            if (!out.breakoutLongTrail2RLock1R.valid)
                out.error += ";G24=" + out.breakoutLongTrail2RLock1R.error;
            if (!out.breakoutShortTrail2RLock1R.valid)
                out.error += ";G25=" + out.breakoutShortTrail2RLock1R.error;
            if (!out.breakoutBothTrail2RLock1R.valid)
                out.error += ";G26=" + out.breakoutBothTrail2RLock1R.error;
            if (!out.breakoutBothTrail3RLock15R.valid)
                out.error += ";G27=" + out.breakoutBothTrail3RLock15R.error;
            if (!out.sparrowLongSwap.valid)
                out.error += ";G28=" + out.sparrowLongSwap.error;
            if (!out.strategy001LongSwap.valid)
                out.error += ";G29=" + out.strategy001LongSwap.error;
            if (!out.strategy001Roi2Stop10.valid)
                out.error += ";G30=" + out.strategy001Roi2Stop10.error;
            if (!out.strategy001Roi1Stop5.valid)
                out.error += ";G31=" + out.strategy001Roi1Stop5.error;
            if (!out.strategy001Roi2Stop5.valid)
                out.error += ";G32=" + out.strategy001Roi2Stop5.error;
            if (!out.strategy001Roi3Stop10.valid)
                out.error += ";G33=" + out.strategy001Roi3Stop10.error;
            if (!out.strategy001Reject4hRange.valid)
                out.error += ";G34=" + out.strategy001Reject4hRange.error;
            if (!out.breakoutShortOnly.valid)
                out.error += ";G35=" + out.breakoutShortOnly.error;
            if (!out.strategy001RejectRangeAndUpImpulse.valid)
                out.error += ";G36=" + out.strategy001RejectRangeAndUpImpulse.error;
            if (!out.breakoutShortOnlyCostStress15x.valid)
                out.error += ";G37=" + out.breakoutShortOnlyCostStress15x.error;
            if (!out.remainingRegimeLong.valid)
                out.error += ";G38=" + out.remainingRegimeLong.error;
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
