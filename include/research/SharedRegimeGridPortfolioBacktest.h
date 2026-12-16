#pragma once

#include "research/RangeGridPlanSchedule.h"
#include "research/RegimeStrategyBacktest.h"
#include "research/SharedTrendGridPortfolioBacktest.h"

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace research {

struct SharedRegimeGridPortfolioBacktestConfig {
    RegimeStrategyBacktestConfig strategy;
    SharedPortfolioExecutionConfig execution;
    DynamicRangeBoundsConfig bounds;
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
        SharedRegimeGridPortfolioBacktestResult out;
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
            !std::isfinite(config.estimatedGridFundingCostRate) ||
            config.estimatedGridFundingCostRate < 0.0)
            return fail("invalid_or_mismatched_shared_regime_grid_input");

        auto strategyConfig = config.strategy;
        strategyConfig.signalsOnly = true;
        out.strategy = RegimeStrategyBacktest{}.run(
            m15, h1, h4, fundingEvents, strategyConfig);
        if (!out.strategy.valid)
            return fail(out.strategy.error.empty()
                ? "causal_strategy_generation_failed"
                : out.strategy.error.c_str());

        std::vector<BacktestSignal> uptrendSignals(m15.candles.size());
        std::vector<BacktestSignal> downtrendSignals(m15.candles.size());
        if (out.strategy.regimes.size() != m15.candles.size() ||
            out.strategy.trendSignals.size() != m15.candles.size())
            return fail("causal_strategy_output_size_mismatch");
        for (std::size_t i = 0; i < m15.candles.size(); ++i) {
            if (out.strategy.regimes[i] == market::Regime::Uptrend)
                uptrendSignals[i] = out.strategy.trendSignals[i];
            else if (out.strategy.regimes[i] == market::Regime::Downtrend)
                downtrendSignals[i] = out.strategy.trendSignals[i];
        }

        std::vector<RangeGridExecutionContext> timeline;
        std::string error;
        if (!buildRangeGridExecutionTimeline(
                minuteBars, m15, h1, out.strategy.regimes, timeline, &error))
            return fail(error.c_str());

        RangeGridCostModel costs;
        costs.entryFeeRate = config.execution.takerFeeRate;
        costs.exitFeeRate = config.execution.takerFeeRate;
        costs.entrySlippageRate = config.execution.slippageBps / 10000.0;
        costs.exitSlippageRate = config.execution.slippageBps / 10000.0;
        costs.fundingCostRate = config.estimatedGridFundingCostRate;

        std::vector<RangeGridScheduledPlan> schedule;
        DynamicRangeBoundsEstimator boundsEstimator(config.bounds);
        if (!buildRangeGridPlanSchedule(
                minuteBars, h1, timeline, boundsEstimator,
                config.grid, costs, schedule, &error))
            return fail(error.c_str());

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
            minuteBars, m15, out.strategy.regimes,
            uptrendSignals, downtrendSignals, schedule,
            sharedFunding, config.execution);
        if (!out.portfolio.valid)
            return fail(out.portfolio.error.empty()
                ? "shared_portfolio_execution_failed"
                : out.portfolio.error.c_str());

        out.valid = true;
        return out;
    }
};

} // namespace research
