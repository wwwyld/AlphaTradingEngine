#pragma once

#include "research/DynamicRangeGrid.h"
#include "research/RangeGridExecutionTimeline.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace research {

struct RangeGridScheduledPlan {
    std::size_t executionBarIndex = 0;
    std::int64_t executionTimeMs = 0;
    std::size_t closedH1Index = RangeGridExecutionContext::unavailableIndex;
    bool rangeActive = false;
    DynamicRangeBounds bounds;
    RangeGridPlan plan;
};

// Produces causal plan revisions only when a new H1 candle becomes actionable,
// or when the confirmed regime enters/leaves Range. Execution is at that 1m open.
// This schedule does not execute orders or manage portfolio state.
template <typename BoundsEstimator>
inline bool buildRangeGridPlanSchedule(
    const market::KlineSeries& minuteBars,
    const market::KlineSeries& h1,
    const std::vector<RangeGridExecutionContext>& timeline,
    const BoundsEstimator& boundsEstimator,
    const RangeGridPlanConfig& planConfig,
    const RangeGridCostModel& costs,
    std::vector<RangeGridScheduledPlan>& out,
    std::string* error = nullptr) {
    out.clear();
    const auto fail = [&](const char* message) {
        if (error) *error = message;
        out.clear();
        return false;
    };
    if (!minuteBars.isValid() || !h1.isValid() ||
        minuteBars.interval != "1m" || h1.interval != "1h" ||
        minuteBars.symbol != h1.symbol ||
        timeline.size() != minuteBars.candles.size())
        return fail("invalid_or_mismatched_grid_plan_schedule_input");

    bool havePrevious = false;
    bool previousRangeActive = false;
    std::size_t previousH1Index = RangeGridExecutionContext::unavailableIndex;
    for (std::size_t i = 0; i < minuteBars.candles.size(); ++i) {
        const auto& context = timeline[i];
        if (context.closedH1Index != RangeGridExecutionContext::unavailableIndex) {
            if (context.closedH1Index >= h1.candles.size())
                return fail("execution_timeline_h1_index_out_of_range");
            if (h1.candles[context.closedH1Index].closeTimeMs >=
                minuteBars.candles[i].openTimeMs)
                return fail("dynamic_grid_schedule_uses_unclosed_h1_candle");
        }

        const bool h1Advanced = !havePrevious ||
            context.closedH1Index != previousH1Index;
        const bool regimeChanged = !havePrevious ||
            context.rangeActive != previousRangeActive;
        if (!h1Advanced && !regimeChanged) continue;

        RangeGridScheduledPlan update;
        update.executionBarIndex = i;
        update.executionTimeMs = minuteBars.candles[i].openTimeMs;
        update.closedH1Index = context.closedH1Index;
        update.rangeActive = context.rangeActive;
        if (context.rangeActive &&
            context.closedH1Index != RangeGridExecutionContext::unavailableIndex) {
            update.bounds = boundsEstimator.estimate(h1, context.closedH1Index);
            if (boundsEstimator.heightEligible(update.bounds))
                update.plan = buildRangeGridPlan(update.bounds, planConfig, costs);
        }
        out.push_back(update);
        havePrevious = true;
        previousRangeActive = context.rangeActive;
        previousH1Index = context.closedH1Index;
    }
    if (error) error->clear();
    return true;
}

} // namespace research
