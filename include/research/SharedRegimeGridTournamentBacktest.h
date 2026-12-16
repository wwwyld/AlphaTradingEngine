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
    SharedRegimeGridTournamentGroup gridOnly;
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
        auto gridOnlySignals = g0Signals;
        // Isolate the range grid from trend orders while preserving the exact
        // same causal regime timeline, H1 bounds, funding and execution costs.
        gridOnlySignals.trendSignals.assign(
            gridOnlySignals.trendSignals.size(), BacktestSignal{});

        auto executionConfig = config.base;
        executionConfig.estimatedGridFundingCostRate = out.estimatedGridFundingCostRate;
        executionConfig.execution.initialEquity = config.base.execution.initialEquity;
        out.g0 = runGroup("G0_no_matrix", minuteOos, m15Prefix, h1Prefix,
            fundingOos, g0Signals, m15Prefix.candles, config.trainBars, config.testBars,
            folds, executionConfig);
        out.g1 = runGroup("G1_matrix", minuteOos, m15Prefix, h1Prefix,
            fundingOos, g1Signals, m15Prefix.candles, config.trainBars, config.testBars,
            folds, executionConfig);
        out.g2 = runGroup("G2_matrix_plus_sentiment", minuteOos, m15Prefix, h1Prefix,
            fundingOos, g2Signals, m15Prefix.candles, config.trainBars, config.testBars,
            folds, executionConfig);
        out.gridOnly = runGroup("G3_grid_only", minuteOos, m15Prefix, h1Prefix,
            fundingOos, gridOnlySignals, m15Prefix.candles, config.trainBars, config.testBars,
            folds, executionConfig);
        if (!out.g0.valid || !out.g1.valid || !out.g2.valid || !out.gridOnly.valid) {
            out.valid = false;
            out.error = "shared_group_failure";
            if (!out.g0.valid) out.error += ";G0=" + out.g0.error;
            if (!out.g1.valid) out.error += ";G1=" + out.g1.error;
            if (!out.g2.valid) out.error += ";G2=" + out.g2.error;
            if (!out.gridOnly.valid) out.error += ";G3=" + out.gridOnly.error;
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
