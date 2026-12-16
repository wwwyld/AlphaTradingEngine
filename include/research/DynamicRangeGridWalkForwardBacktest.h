#pragma once

#include "research/DynamicRangeGridSimulator.h"
#include "research/RangeGridPlanSchedule.h"
#include "research/RegimeWalkForwardBacktest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace research {

struct DynamicRangeGridWalkForwardConfig {
    DynamicRangeBoundsConfig bounds;
    RangeGridPlanConfig plan;
    RangeGridSimulationConfig simulation;
    // Explicit override; zero uses a causal estimate from prior funding observations.
    double estimatedFundingCostRate = 0.0;
    std::int64_t fundingLookbackMs = 30LL * 24LL * 60LL * 60LL * 1000LL;
    double estimatedHoldingHours = 24.0;
};

struct DynamicRangeGridWalkForwardFold {
    std::size_t testStart = 0;
    std::size_t testEnd = 0;
    double startEquity = 0.0;
    double endEquity = 0.0;
    double netReturn = 0.0;
    double fees = 0.0;
    double funding = 0.0;
    std::size_t fills = 0;
    std::size_t cancelledOrders = 0;
    std::size_t rejectedOrders = 0;
    std::size_t stopExits = 0;
    std::size_t targetExits = 0;
    std::size_t regimeUnwinds = 0;
    std::vector<RangeGridLedgerEvent> ledger;
};

struct DynamicRangeGridWalkForwardResult {
    bool valid = false;
    std::string error;
    double initialEquity = 0.0;
    double finalEquity = 0.0;
    double totalReturn = 0.0;
    double fees = 0.0;
    double funding = 0.0;
    std::size_t folds = 0;
    std::size_t fills = 0;
    std::size_t cancelledOrders = 0;
    std::size_t rejectedOrders = 0;
    std::size_t stopExits = 0;
    std::size_t targetExits = 0;
    std::size_t regimeUnwinds = 0;
    std::vector<DynamicRangeGridWalkForwardFold> ledger;
};

// Grid-only OOS replay driven by the already-frozen regime decisions from the
// trend WFO. Each fold starts flat, receives only its own 1m bars/funding events,
// and compounds equity between folds. This is an ablation, not a combined
// trend+grid portfolio result.
class DynamicRangeGridWalkForwardBacktest {
public:
    DynamicRangeGridWalkForwardResult run(
        const market::KlineSeries& minuteBars,
        const market::KlineSeries& m15,
        const market::KlineSeries& h1,
        const std::vector<FundingEvent>& funding,
        const RegimeWalkForwardResult& regimeWfo,
        DynamicRangeGridWalkForwardConfig config = {}) const {
        DynamicRangeGridWalkForwardResult out;
        out.initialEquity = config.simulation.initialEquity;
        out.finalEquity = out.initialEquity;
        const auto fail = [&](const char* message) {
            out.valid = false;
            out.error = message;
            return out;
        };
        if (!minuteBars.isValid() || !m15.isValid() || !h1.isValid() ||
            minuteBars.interval != "1m" || m15.interval != "15m" ||
            h1.interval != "1h" || minuteBars.symbol != m15.symbol ||
            minuteBars.symbol != h1.symbol || !regimeWfo.valid ||
            regimeWfo.ledger.empty() || !std::isfinite(out.initialEquity) ||
            out.initialEquity <= 0.0 ||
            !std::isfinite(config.estimatedFundingCostRate) ||
            config.estimatedFundingCostRate < 0.0 ||
            config.fundingLookbackMs <= 0 ||
            !std::isfinite(config.estimatedHoldingHours) ||
            config.estimatedHoldingHours <= 0.0)
            return fail("invalid_dynamic_grid_walk_forward_input");
        for (std::size_t i = 0; i < funding.size(); ++i) {
            if (funding[i].timestampMs <= 0 ||
                !std::isfinite(funding[i].markPrice) || funding[i].markPrice <= 0.0 ||
                !std::isfinite(funding[i].fundingRate) ||
                (i > 0 && funding[i].timestampMs <= funding[i - 1].timestampMs))
                return fail("invalid_or_unordered_wfo_funding_events");
        }

        const auto prefix = [](const market::KlineSeries& source,
                               std::int64_t endTime) {
            market::KlineSeries result{source.symbol, source.interval, {}};
            const auto end = std::upper_bound(
                source.candles.begin(), source.candles.end(), endTime,
                [](std::int64_t time, const market::Candle& candle) {
                    return time < candle.closeTimeMs;
                });
            result.candles.assign(source.candles.begin(), end);
            return result;
        };

        double equity = out.initialEquity;
        std::int64_t previousEndTime = 0;
        for (const auto& regimeFold : regimeWfo.ledger) {
            if (regimeFold.testStart >= regimeFold.testEnd ||
                regimeFold.testEnd > m15.candles.size() ||
                regimeFold.testRegimes.size() != regimeFold.testEnd)
                return fail("regime_wfo_fold_indices_or_regimes_invalid");

            const auto startTime = m15.candles[regimeFold.testStart].openTimeMs;
            const auto endTime = m15.candles[regimeFold.testEnd - 1].closeTimeMs;
            if (startTime <= previousEndTime)
                return fail("overlapping_or_unordered_oos_folds");
            previousEndTime = endTime;

            market::KlineSeries minuteOos{minuteBars.symbol, minuteBars.interval, {}};
            const auto minuteBegin = std::lower_bound(
                minuteBars.candles.begin(), minuteBars.candles.end(), startTime,
                [](const market::Candle& candle, std::int64_t time) {
                    return candle.openTimeMs < time;
                });
            const auto minuteEnd = std::upper_bound(
                minuteBegin, minuteBars.candles.end(), endTime,
                [](std::int64_t time, const market::Candle& candle) {
                    return time < candle.closeTimeMs;
                });
            minuteOos.candles.assign(minuteBegin, minuteEnd);
            if (minuteOos.candles.empty() ||
                minuteOos.candles.front().openTimeMs < startTime ||
                minuteOos.candles.back().closeTimeMs > endTime)
                return fail("missing_or_out_of_window_1m_oos_coverage");

            const auto m15Prefix = prefix(m15, endTime);
            const auto h1Prefix = prefix(h1, endTime);
            if (m15Prefix.candles.size() != regimeFold.testRegimes.size())
                return fail("regime_series_prefix_size_mismatch");

            std::vector<RangeGridExecutionContext> timeline;
            std::string error;
            if (!buildRangeGridExecutionTimeline(
                    minuteOos, m15Prefix, h1Prefix,
                    regimeFold.testRegimes, timeline, &error))
                return fail("dynamic_grid_execution_timeline_failed");

            double fundingCostRate = config.estimatedFundingCostRate;
            if (fundingCostRate == 0.0) {
                const std::int64_t historyStart = startTime > config.fundingLookbackMs
                    ? startTime - config.fundingLookbackMs : 0;
                const auto historyBegin = std::lower_bound(
                    funding.begin(), funding.end(), historyStart,
                    [](const FundingEvent& event, std::int64_t time) {
                        return event.timestampMs < time;
                    });
                const auto historyEnd = std::lower_bound(
                    funding.begin(), funding.end(), startTime,
                    [](const FundingEvent& event, std::int64_t time) {
                        return event.timestampMs < time;
                    });
                const auto observations = static_cast<std::size_t>(
                    std::distance(historyBegin, historyEnd));
                if (observations < 3)
                    return fail("insufficient_prior_funding_history_for_grid_rr");
                double absoluteRateSum = 0.0;
                for (auto it = historyBegin; it != historyEnd; ++it)
                    absoluteRateSum += std::abs(it->fundingRate);
                const double meanAbsoluteRate =
                    absoluteRateSum / static_cast<double>(observations);
                fundingCostRate = meanAbsoluteRate *
                    (config.estimatedHoldingHours / 8.0);
                if (!std::isfinite(fundingCostRate))
                    return fail("invalid_historical_funding_cost_estimate");
            }

            RangeGridCostModel costs;
            costs.entryFeeRate = config.simulation.takerFeeRate;
            costs.exitFeeRate = config.simulation.takerFeeRate;
            costs.entrySlippageRate = config.simulation.slippageBps / 10000.0;
            costs.exitSlippageRate = config.simulation.slippageBps / 10000.0;
            costs.fundingCostRate = fundingCostRate;

            std::vector<RangeGridScheduledPlan> schedule;
            if (!buildRangeGridPlanSchedule(
                    minuteOos, h1Prefix, timeline,
                    DynamicRangeBoundsEstimator(config.bounds),
                    config.plan, costs, schedule, &error))
                return fail("dynamic_grid_plan_schedule_failed");
            if (schedule.empty() || schedule.front().executionBarIndex != 0)
                return fail("dynamic_grid_schedule_missing_initial_state");

            std::vector<RangeGridFundingEvent> foldFunding;
            const auto fundingBegin = std::lower_bound(
                funding.begin(), funding.end(), minuteOos.candles.front().openTimeMs,
                [](const FundingEvent& event, std::int64_t time) {
                    return event.timestampMs < time;
                });
            const auto fundingEnd = std::upper_bound(
                fundingBegin, funding.end(), minuteOos.candles.back().openTimeMs,
                [](std::int64_t time, const FundingEvent& event) {
                    return time < event.timestampMs;
                });
            for (auto it = fundingBegin; it != fundingEnd; ++it)
                foldFunding.push_back({it->timestampMs, it->markPrice, it->fundingRate});

            auto simulationConfig = config.simulation;
            simulationConfig.initialEquity = equity;
            const auto simulated = DynamicRangeGridSimulator{}.run(
                minuteOos, schedule, foldFunding, simulationConfig);
            if (!simulated.valid) {
                out.valid = false;
                out.error = "dynamic_grid_oos_simulation_failed_fold_" +
                    std::to_string(out.ledger.size() + 1) + ":" + simulated.error;
                return out;
            }

            DynamicRangeGridWalkForwardFold fold;
            fold.testStart = regimeFold.testStart;
            fold.testEnd = regimeFold.testEnd;
            fold.startEquity = equity;
            fold.endEquity = simulated.finalEquity;
            fold.netReturn = equity > 0.0 ? simulated.finalEquity / equity - 1.0 : 0.0;
            fold.fees = simulated.totalFees;
            fold.funding = simulated.totalFunding;
            fold.fills = simulated.fills;
            fold.cancelledOrders = simulated.cancelledOrders;
            fold.rejectedOrders = simulated.rejectedOrders;
            fold.stopExits = simulated.stopExits;
            fold.targetExits = simulated.targetExits;
            fold.regimeUnwinds = simulated.regimeUnwinds;
            fold.ledger = simulated.ledger;
            out.ledger.push_back(std::move(fold));

            equity = simulated.finalEquity;
            out.fees += simulated.totalFees;
            out.funding += simulated.totalFunding;
            out.fills += simulated.fills;
            out.cancelledOrders += simulated.cancelledOrders;
            out.rejectedOrders += simulated.rejectedOrders;
            out.stopExits += simulated.stopExits;
            out.targetExits += simulated.targetExits;
            out.regimeUnwinds += simulated.regimeUnwinds;
        }

        if (!std::isfinite(equity) || equity <= 0.0)
            return fail("invalid_dynamic_grid_wfo_final_equity");
        out.folds = out.ledger.size();
        out.finalEquity = equity;
        out.totalReturn = equity / out.initialEquity - 1.0;
        out.valid = out.folds > 0 && std::isfinite(out.totalReturn) &&
                    std::isfinite(out.fees) && std::isfinite(out.funding);
        if (!out.valid) out.error = "invalid_dynamic_grid_wfo_result";
        return out;
    }
};

} // namespace research
