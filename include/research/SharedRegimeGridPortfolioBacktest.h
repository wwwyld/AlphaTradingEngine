#pragma once

#include "research/RangeGridPlanSchedule.h"
#include "research/RegimeStrategyBacktest.h"
#include "research/SharedTrendGridPortfolioBacktest.h"
#include "research/SparrowLongPortfolioAdapter.h"
#include "research/Strategy001LongPortfolioAdapter.h"

#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace research {

struct SharedRegimeGridPortfolioBacktestConfig {
    RegimeStrategyBacktestConfig strategy;
    SharedPortfolioExecutionConfig execution;
    Strategy001LongPortfolioConfig strategy001;
    bool strategy001RejectFourHourRangeEntries = false;
    bool strategy001RejectFourHourUpImpulseEntries = false;
    DynamicRangeBoundsConfig bounds;
    bool useSwingStructureBounds = false;
    SwingStructureBoundsConfig swingBounds;
    RangeGridPlanConfig grid;
    // Estimated cumulative funding drag over a grid level's planned holding
    // period. Actual historical funding is still settled by the shared engine.
    double estimatedGridFundingCostRate = 0.001;
};

struct SharedRegimeGridPortfolioBacktestResult {
    bool valid = false;
    std::string error;
    RegimeStrategyBacktestResult strategy;
    SharedTrendGridPortfolioBacktestResult portfolio;
    std::size_t gridPlanRevisions = 0;
    std::size_t eligibleGridRevisions = 0;
    std::size_t proposedGridLevels = 0;
    std::size_t acceptedGridLevels = 0;
    std::vector<RangeGridScheduledPlan> gridSchedule;
};

// End-to-end causal research pipeline:
// M15/H1/H4 regime + trend signals -> 1m/H1 dynamic grid schedule ->
// one shared 1m account, risk budget, funding stream and execution ledger.
class SharedRegimeGridPortfolioBacktest {
public:
    SharedRegimeGridPortfolioBacktestResult run(
        const market::KlineSeries& minuteBars,
        const market::KlineSeries& m15,
        const market::KlineSeries& h1,
        const market::KlineSeries& h4,
        const std::vector<FundingEvent>& fundingEvents,
        SharedRegimeGridPortfolioBacktestConfig config = {}) const {
        SharedRegimeGridPortfolioBacktestResult failed;
        auto strategyConfig = config.strategy;
        strategyConfig.signalsOnly = true;
        auto generated = RegimeStrategyBacktest{}.run(
            m15, h1, h4, fundingEvents, strategyConfig);
        if (!generated.valid) {
            failed.error = generated.error.empty()
                ? "causal_strategy_generation_failed" : generated.error;
            failed.strategy = std::move(generated);
            return failed;
        }
        auto out = runPrepared(minuteBars, m15, h1, generated.regimes,
                               generated.trendSignals, fundingEvents, config,
                               {}, {}, generated.unknownLongSignals);
        out.strategy = std::move(generated);
        return out;
    }

    // Full replacement experiment: Sparrow owns long entries/exits; the
    // original regime-generated short stream and dynamic grid are preserved.
    SharedRegimeGridPortfolioBacktestResult runSparrowLongSwap(
        const market::KlineSeries& minuteBars,
        const market::KlineSeries& minuteHistory,
        const market::KlineSeries& m15,
        const market::KlineSeries& h1,
        const std::vector<market::Regime>& regimes15,
        const std::vector<BacktestSignal>& originalShortSignals,
        const std::vector<FundingEvent>& fundingEvents,
        SharedRegimeGridPortfolioBacktestConfig config = {}) const {
        SharedRegimeGridPortfolioBacktestResult failed;
        if (originalShortSignals.size() != m15.candles.size() ||
            regimes15.size() != m15.candles.size()) {
            failed.error = "invalid_sparrow_swap_short_signal_stream";
            return failed;
        }
        if (!minuteHistory.isValid() || minuteHistory.interval != "1m" ||
            minuteHistory.symbol != minuteBars.symbol || minuteBars.candles.empty()) {
            failed.error = "invalid_sparrow_minute_warmup_history";
            return failed;
        }
        market::KlineSeries fiveMinuteBars;
        std::string error;
        if (!aggregateClosedMinuteBarsToFiveMinutes(minuteHistory, fiveMinuteBars, &error)) {
            failed.error = error;
            return failed;
        }
        const auto allSignals = SparrowLongStrategy{}.generate(fiveMinuteBars);
        // Keep only signals whose true next 1m execution open falls inside OOS.
        // This uses full-history EMA warm-up without importing training trades.
        std::vector<SparrowLongEvent> oosSignals;
        const auto oosStart = minuteBars.candles.front().openTimeMs;
        const auto oosEnd = minuteBars.candles.back().openTimeMs;
        for (const auto& signal : allSignals) {
            const auto next = std::upper_bound(minuteHistory.candles.begin(),
                minuteHistory.candles.end(), signal.signalCloseTimeMs,
                [](std::int64_t time, const market::Candle& candle) {
                    return time < candle.openTimeMs;
                });
            if (next != minuteHistory.candles.end() &&
                next->openTimeMs >= oosStart && next->openTimeMs <= oosEnd)
                oosSignals.push_back(signal);
        }
        std::vector<SparrowLongExecutionEvent> mapped;
        if (!mapSparrowEventsToNextMinuteOpen(oosSignals, minuteBars, mapped, &error)) {
            failed.error = error;
            return failed;
        }
        const auto sparrow = buildSparrowLongPortfolioEvents(
            fiveMinuteBars, minuteBars, mapped,
            config.execution.initialEquity, config.execution.maxRiskFraction);
        if (!sparrow.valid) {
            failed.error = sparrow.error;
            return failed;
        }
        std::vector<BacktestSignal> shortOnly(m15.candles.size());
        for (std::size_t i = 0; i < regimes15.size(); ++i)
            if (regimes15[i] == market::Regime::Downtrend)
                shortOnly[i] = originalShortSignals[i];
        return runPrepared(minuteBars, m15, h1, regimes15, shortOnly,
            fundingEvents, config, sparrow.orders, sparrow.exits);
    }

    // Full official Strategy001 replacement: EMA/Heikin-Ashi signals,
    // exit_profit_only, 5%/4%/3%/1% ROI ladder and -10% stoploss.
    SharedRegimeGridPortfolioBacktestResult runStrategy001LongSwap(
        const market::KlineSeries& minuteBars,
        const market::KlineSeries& minuteHistory,
        const market::KlineSeries& m15,
        const market::KlineSeries& h1,
        const std::vector<market::Regime>& regimes15,
        const std::vector<BacktestSignal>& originalShortSignals,
        const std::vector<FundingEvent>& fundingEvents,
        SharedRegimeGridPortfolioBacktestConfig config = {}) const {
        SharedRegimeGridPortfolioBacktestResult failed;
        if (originalShortSignals.size() != m15.candles.size() ||
            regimes15.size() != m15.candles.size() || minuteBars.candles.empty() ||
            !minuteHistory.isValid() || minuteHistory.interval != "1m" ||
            minuteHistory.symbol != minuteBars.symbol) {
            failed.error = "invalid_strategy001_swap_input";
            return failed;
        }
        market::KlineSeries fiveMinuteBars;
        std::string error;
        if (!aggregateClosedMinuteBarsToFiveMinutes(minuteHistory, fiveMinuteBars, &error)) {
            failed.error = error;
            return failed;
        }
        const auto allSignals = Strategy001LongStrategy{}.generate(
            fiveMinuteBars,
            config.strategy001RejectFourHourRangeEntries,
            config.strategy001RejectFourHourUpImpulseEntries);
        std::vector<SparrowLongEvent> oosSignals;
        const auto oosStart = minuteBars.candles.front().openTimeMs;
        const auto oosEnd = minuteBars.candles.back().openTimeMs;
        for (const auto& signal : allSignals) {
            const auto next = std::upper_bound(minuteHistory.candles.begin(),
                minuteHistory.candles.end(), signal.signalCloseTimeMs,
                [](std::int64_t time, const market::Candle& candle) {
                    return time < candle.openTimeMs;
                });
            if (next != minuteHistory.candles.end() &&
                next->openTimeMs >= oosStart && next->openTimeMs <= oosEnd)
                oosSignals.push_back(signal);
        }
        std::vector<SparrowLongExecutionEvent> mapped;
        if (!mapSparrowEventsToNextMinuteOpen(oosSignals, minuteBars, mapped, &error)) {
            failed.error = error;
            return failed;
        }
        const auto strategy001 = buildStrategy001LongPortfolioEvents(
            minuteBars, mapped, config.execution.initialEquity,
            config.execution.maxRiskFraction, config.execution.slippageBps,
            config.strategy001);
        if (!strategy001.valid) {
            failed.error = strategy001.error;
            return failed;
        }
        std::vector<BacktestSignal> shortOnly(m15.candles.size());
        for (std::size_t i = 0; i < regimes15.size(); ++i)
            if (regimes15[i] == market::Regime::Downtrend)
                shortOnly[i] = originalShortSignals[i];
        return runPrepared(minuteBars, m15, h1, regimes15, shortOnly,
            fundingEvents, config, strategy001.orders, strategy001.exits);
    }

    // Reuses already-generated causal signals across OOS folds. The minute
    // series may be a test-only slice while M15/H1 retain their warm-up prefix.
    SharedRegimeGridPortfolioBacktestResult runPrepared(
        const market::KlineSeries& minuteBars,
        const market::KlineSeries& m15,
        const market::KlineSeries& h1,
        const std::vector<market::Regime>& regimes15,
        const std::vector<BacktestSignal>& trendSignals,
        const std::vector<FundingEvent>& fundingEvents,
        SharedRegimeGridPortfolioBacktestConfig config = {},
        const std::vector<SharedPortfolioEntryOrder>& additionalOrders = {},
        const std::vector<SharedPortfolioStrategyExitEvent>& strategyExits = {},
        const std::vector<BacktestSignal>& unknownLongSignals = {}) const {
        SharedRegimeGridPortfolioBacktestResult out;
        const auto fail = [&](const char* message) {
            out.valid = false;
            out.error = message;
            return out;
        };
        if (!minuteBars.isValid() || !m15.isValid() || !h1.isValid() ||
            minuteBars.interval != "1m" || m15.interval != "15m" ||
            h1.interval != "1h" || minuteBars.symbol != m15.symbol ||
            minuteBars.symbol != h1.symbol ||
            regimes15.size() != m15.candles.size() ||
            trendSignals.size() != m15.candles.size() ||
            !std::isfinite(config.estimatedGridFundingCostRate) ||
            config.estimatedGridFundingCostRate < 0.0)
            return fail("invalid_or_mismatched_shared_regime_grid_input");

        std::vector<BacktestSignal> uptrendSignals(m15.candles.size());
        std::vector<BacktestSignal> downtrendSignals(m15.candles.size());
        for (std::size_t i = 0; i < m15.candles.size(); ++i) {
            if (regimes15[i] == market::Regime::Uptrend)
                uptrendSignals[i] = trendSignals[i];
            else if (regimes15[i] == market::Regime::Downtrend)
                downtrendSignals[i] = trendSignals[i];
        }

        std::vector<RangeGridExecutionContext> timeline;
        std::string error;
        if (!buildRangeGridExecutionTimeline(
                minuteBars, m15, h1, regimes15, timeline, &error))
            return fail(error.c_str());

        RangeGridCostModel costs;
        costs.entryFeeRate = config.execution.takerFeeRate;
        costs.exitFeeRate = config.execution.takerFeeRate;
        costs.entrySlippageRate = config.execution.slippageBps / 10000.0;
        costs.exitSlippageRate = config.execution.slippageBps / 10000.0;
        costs.fundingCostRate = config.estimatedGridFundingCostRate;

        std::vector<RangeGridScheduledPlan> schedule;
        if (config.useSwingStructureBounds) {
            SwingStructureBoundsEstimator boundsEstimator(config.swingBounds);
            if (!buildRangeGridPlanSchedule(minuteBars, h1, timeline, boundsEstimator,
                    config.grid, costs, schedule, &error)) return fail(error.c_str());
        } else {
            DynamicRangeBoundsEstimator boundsEstimator(config.bounds);
            if (!buildRangeGridPlanSchedule(minuteBars, h1, timeline, boundsEstimator,
                    config.grid, costs, schedule, &error)) return fail(error.c_str());
        }

        out.gridSchedule = schedule;
        out.gridPlanRevisions = schedule.size();
        for (const auto& revision : schedule) {
            if (!revision.rangeActive || !revision.plan.eligible) continue;
            ++out.eligibleGridRevisions;
            out.proposedGridLevels += revision.plan.proposedLevels;
            out.acceptedGridLevels += revision.plan.levels.size();
        }

        std::vector<SharedPortfolioFundingPoint> sharedFunding;
        sharedFunding.reserve(fundingEvents.size());
        for (const auto& event : fundingEvents)
            sharedFunding.push_back({
                event.timestampMs, event.markPrice, event.fundingRate
            });

        out.portfolio = SharedTrendGridPortfolioBacktest{}.run(
            minuteBars, m15, regimes15, uptrendSignals, downtrendSignals,
            schedule, sharedFunding, config.execution, additionalOrders, strategyExits,
            unknownLongSignals);
        if (!out.portfolio.valid)
            return fail(out.portfolio.error.empty()
                ? "shared_portfolio_execution_failed"
                : out.portfolio.error.c_str());

        out.valid = true;
        return out;
    }
};

} // namespace research
