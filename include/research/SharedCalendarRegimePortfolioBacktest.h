#pragma once

#include "market/CalendarRegimeClassifier.h"
#include "research/CalendarTrendPullbackStrategy.h"
#include "research/DynamicRangeGrid.h"
#include "research/SharedTrendGridPortfolioExecution.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace research {

struct SharedCalendarRegimePortfolioConfig {
    market::CalendarRegimeClassifierConfig classifier;
    CalendarTrendPullbackConfig trend;
    DynamicRangeBoundsConfig bounds;
    RangeGridPlanConfig grid;
    SharedPortfolioExecutionConfig execution;
    double estimatedGridFundingCostRate = 0.001;
};

struct SharedCalendarRegimePortfolioResult {
    bool valid = false;
    std::string error;
    std::vector<market::CalendarRegimeDecision> decisions;
    std::vector<market::Regime> dailyRegimes;
    std::vector<BacktestSignal> dailyTrendSignals;
    SharedPortfolioExecutionResult portfolio;
    std::size_t proposedGridLevels = 0;
    std::size_t acceptedGridLevels = 0;
    std::size_t eligibleGridDays = 0;
};

// Monthly context + weekly structure + daily signal generation, all executed
// by the existing shared 1m account. Every daily decision activates only at
// the first minute open strictly after that daily candle has closed.
class SharedCalendarRegimePortfolioBacktest {
public:
    SharedCalendarRegimePortfolioResult run(
        const market::KlineSeries& minuteBars,
        const market::KlineSeries& monthly,
        const market::KlineSeries& weekly,
        const market::KlineSeries& daily,
        const std::vector<FundingEvent>& fundingEvents = {},
        SharedCalendarRegimePortfolioConfig config = {}) const {
        SharedCalendarRegimePortfolioResult out;
        const auto fail = [&](const char* message) {
            out.valid = false;
            out.error = message;
            return out;
        };
        if (!minuteBars.isValid() || minuteBars.interval != "1m" ||
            minuteBars.symbol != monthly.symbol ||
            minuteBars.symbol != weekly.symbol ||
            minuteBars.symbol != daily.symbol ||
            !std::isfinite(config.estimatedGridFundingCostRate) ||
            config.estimatedGridFundingCostRate < 0.0)
            return fail("invalid_or_mismatched_calendar_shared_portfolio_input");

        std::string error;
        if (!market::CalendarRegimeClassifier(config.classifier).build(
                monthly, weekly, daily, out.decisions, &error))
            return fail(error.empty() ? "calendar_regime_classification_failed" :
                                       error.c_str());

        out.dailyTrendSignals = CalendarTrendPullbackStrategy(config.trend).generate(
            daily, out.decisions);
        out.dailyRegimes.resize(daily.candles.size(), market::Regime::Unknown);
        for (std::size_t i = 0; i < out.decisions.size(); ++i)
            if (out.decisions[i].valid)
                out.dailyRegimes[i] = out.decisions[i].combinedScores.strongest();

        const auto firstMinuteAfter = [&](std::int64_t closeTime) {
            return std::upper_bound(minuteBars.candles.begin(),
                minuteBars.candles.end(), closeTime,
                [](std::int64_t time, const market::Candle& candle) {
                    return time < candle.openTimeMs;
                });
        };

        std::vector<std::size_t> actionableBars(daily.candles.size(),
            std::numeric_limits<std::size_t>::max());
        for (std::size_t i = 0; i < daily.candles.size(); ++i) {
            const auto it = firstMinuteAfter(daily.candles[i].closeTimeMs);
            if (it != minuteBars.candles.end())
                actionableBars[i] = static_cast<std::size_t>(
                    it - minuteBars.candles.begin());
        }

        std::vector<SharedPortfolioEntryOrder> orders;
        std::vector<SharedPortfolioRegimePoint> regimeSchedule;
        std::uint64_t nextOrderId = 1;
        DynamicRangeBoundsEstimator boundsEstimator(config.bounds);
        RangeGridCostModel gridCosts;
        gridCosts.entryFeeRate = config.execution.takerFeeRate;
        gridCosts.exitFeeRate = config.execution.takerFeeRate;
        gridCosts.entrySlippageRate = config.execution.slippageBps / 10000.0;
        gridCosts.exitSlippageRate = config.execution.slippageBps / 10000.0;
        gridCosts.fundingCostRate = config.estimatedGridFundingCostRate;

        for (std::size_t i = 0; i < daily.candles.size(); ++i) {
            if (actionableBars[i] == std::numeric_limits<std::size_t>::max())
                continue;
            const auto executionBar = actionableBars[i];
            const auto regime = out.dailyRegimes[i];
            regimeSchedule.push_back({executionBar, regime});

            const auto& signal = out.dailyTrendSignals[i];
            const bool directionMatches =
                (regime == market::Regime::Uptrend && signal.side == TradeSide::Long) ||
                (regime == market::Regime::Downtrend && signal.side == TradeSide::Short);
            if (signal.valid && directionMatches) {
                const double reference = signal.signalClose > 0.0
                    ? signal.signalClose : daily.candles[i].close;
                const double stopDistance = std::abs(reference - signal.stopPrice);
                if (!std::isfinite(stopDistance) || stopDistance <= 0.0 ||
                    !std::isfinite(signal.riskMultiplier) ||
                    signal.riskMultiplier <= 0.0)
                    return fail("invalid_calendar_trend_signal_geometry");
                SharedPortfolioEntryOrder order;
                order.orderId = nextOrderId++;
                order.activationBar = executionBar;
                order.sleeve = SharedPortfolioSleeve::Trend;
                order.side = signal.side == TradeSide::Long
                    ? SharedPortfolioSide::Long : SharedPortfolioSide::Short;
                order.kind = SharedPortfolioOrderKind::MarketAtOpen;
                order.requestedQuantity = config.execution.initialEquity *
                    config.execution.maxRiskFraction * signal.riskMultiplier /
                    stopDistance;
                order.stopPrice = signal.stopPrice;
                order.targetPrice = signal.targetPrice;
                order.signalFeatures = {
                    signal.signalClose, signal.strategyAtr, signal.trendEma,
                    signal.h1FastEma, signal.h1SlowEma, 0.0, 0.0,
                    signal.priorHigh, signal.priorLow, signal.swingLow,
                    signal.swingHigh, signal.breakoutDistanceAtr,
                    signal.stopDistanceAtr, signal.targetDistanceAtr,
                    signal.pullbackDetected, signal.breakoutConfirmed
                };
                orders.push_back(order);
            }

            if (regime != market::Regime::Range) continue;
            const auto bounds = boundsEstimator.estimate(daily, i);
            if (!boundsEstimator.heightEligible(bounds)) continue;
            const auto plan = buildRangeGridPlan(bounds, config.grid, gridCosts);
            if (!plan.eligible) continue;
            ++out.eligibleGridDays;
            out.proposedGridLevels += plan.proposedLevels;
            out.acceptedGridLevels += plan.levels.size();

            std::size_t expiry = std::numeric_limits<std::size_t>::max();
            for (std::size_t next = i + 1; next < actionableBars.size(); ++next) {
                if (actionableBars[next] != std::numeric_limits<std::size_t>::max()) {
                    expiry = actionableBars[next] - 1;
                    break;
                }
            }
            for (const auto& level : plan.levels) {
                SharedPortfolioEntryOrder order;
                order.orderId = nextOrderId++;
                order.activationBar = executionBar;
                order.sleeve = SharedPortfolioSleeve::DynamicGrid;
                order.side = level.isLong ? SharedPortfolioSide::Long
                                          : SharedPortfolioSide::Short;
                order.kind = SharedPortfolioOrderKind::Limit;
                order.requestedQuantity = level.quantity;
                order.limitPrice = level.entry;
                order.stopPrice = level.stop;
                order.targetPrice = level.target;
                order.rangeOnly = true;
                order.expiryBar = expiry;
                orders.push_back(order);
            }
        }

        std::stable_sort(orders.begin(), orders.end(),
            [](const SharedPortfolioEntryOrder& a,
               const SharedPortfolioEntryOrder& b) {
                if (a.activationBar != b.activationBar)
                    return a.activationBar < b.activationBar;
                return a.orderId < b.orderId;
            });

        std::vector<SharedPortfolioFundingPoint> funding;
        funding.reserve(fundingEvents.size());
        for (const auto& event : fundingEvents)
            funding.push_back({event.timestampMs, event.markPrice, event.fundingRate});

        out.portfolio = SharedTrendGridPortfolioExecution{}.run(
            minuteBars, orders, regimeSchedule, funding, config.execution);
        if (!out.portfolio.valid)
            return fail(out.portfolio.error.empty()
                ? "calendar_shared_portfolio_execution_failed"
                : out.portfolio.error.c_str());
        out.valid = true;
        return out;
    }
};

} // namespace research
