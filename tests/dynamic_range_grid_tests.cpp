#include "research/DynamicRangeGrid.h"
#include "research/RangeGridSimulator.h"
#include "research/RangeGridExecutionTimeline.h"
#include "research/RangeGridPlanLifecycle.h"
#include "research/RangeGridPlanSchedule.h"
#include "research/DynamicRangeGridSimulator.h"
#include "research/DynamicRangeGridWalkForwardBacktest.h"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace {
market::KlineSeries makeSeries() {
    market::KlineSeries series;
    series.symbol = "BTCUSDT";
    series.interval = "1h";
    double previous = 100.0;
    for (int i = 0; i < 60; ++i) {
        market::Candle c;
        c.openTimeMs = static_cast<std::int64_t>(i) * 3600000;
        c.closeTimeMs = c.openTimeMs + 3599999;
        c.open = previous;
        c.close = 100.0 + (i % 2 == 0 ? 1.0 : -1.0);
        c.high = 110.0 + (i == 59 ? 50.0 : 0.0);
        c.low = 90.0;
        c.volume = 1.0;
        series.candles.push_back(c);
        previous = c.close;
    }
    return series;
}

int testCausalClosedPrefix() {
    auto series = makeSeries();
    research::DynamicRangeBoundsEstimator estimator({48, 14, 2.0});
    const auto before = estimator.estimate(series, 58);
    const auto after = estimator.estimate(series, 59);
    if (!before.valid || !after.valid) return 1;
    if (before.resistance >= 150.0 || after.resistance != 160.0) return 2;
    if (before.lastBar != 58 || after.lastBar != 59) return 3;
    return 0;
}

int testInsufficientHistoryAndHeightGate() {
    auto series = makeSeries();
    research::DynamicRangeBoundsEstimator estimator({48, 14, 1000.0});
    if (estimator.estimate(series, 46).valid) return 1;
    const auto bounds = estimator.estimate(series, 59);
    if (!bounds.valid || estimator.heightEligible(bounds)) return 2;
    research::DynamicRangeBoundsEstimator permissive({48, 14, 0.0});
    if (!permissive.heightEligible(permissive.estimate(series, 59))) return 3;
    return 0;
}

int testPerLevelNetRR() {
    research::RangeGridCostModel costs;
    costs.entryFeeRate = 0.0004;
    costs.exitFeeRate = 0.0004;
    costs.entrySlippageRate = 0.0002;
    costs.exitSlippageRate = 0.0002;
    costs.fundingCostRate = 0.0001;
    research::RangeGridLevelCandidate good{true, 100.0, 112.0, 96.0, 1.0};
    const auto pass = research::assessRangeGridLevel(good, costs, 2.5);
    if (!pass.valid || !pass.eligible || pass.netRewardRisk < 2.5) return 1;
    research::RangeGridLevelCandidate poor{true, 100.0, 105.0, 96.0, 1.0};
    const auto fail = research::assessRangeGridLevel(poor, costs, 2.5);
    if (!fail.valid || fail.eligible) return 2;
    research::RangeGridLevelCandidate wrongSide{true, 100.0, 95.0, 96.0, 1.0};
    if (research::assessRangeGridLevel(wrongSide, costs, 2.5).valid) return 3;
    return 0;
}

int testGridPlanFiltersEachLevelByNetRR() {
    research::DynamicRangeBounds bounds;
    bounds.valid = true;
    bounds.support = 90.0;
    bounds.resistance = 110.0;
    bounds.height = 20.0;
    bounds.atr = 2.0;
    bounds.heightAtr = 10.0;
    research::RangeGridCostModel costs;
    costs.entryFeeRate = 0.0004;
    costs.exitFeeRate = 0.0004;
    costs.entrySlippageRate = 0.0002;
    costs.exitSlippageRate = 0.0002;
    costs.fundingCostRate = 0.0001;
    research::RangeGridPlanConfig config;
    config.intervals = 8;
    config.stopBufferAtr = 0.25;
    config.quantityPerLevel = 0.001;
    config.minimumNetRewardRisk = 2.5;
    config.minimumEligibleLevels = 2;
    const auto plan = research::buildRangeGridPlan(bounds, config, costs);
    if (!plan.eligible || plan.levels.size() < 2 ||
        plan.proposedLevels != 7 ||
        plan.rejectedLevels + plan.levels.size() != plan.proposedLevels) return 1;
    for (const auto& level : plan.levels) {
        const auto assessment = research::assessRangeGridLevel(level, costs, 2.5);
        if (!assessment.eligible || assessment.netRewardRisk < 2.5) return 2;
    }
    bounds.heightAtr = 1.5;
    config.minimumNetRewardRisk = 2.5;
    const auto narrow = research::buildRangeGridPlan(bounds, config, costs);
    if (narrow.eligible || !narrow.levels.empty()) return 4;
    bounds.heightAtr = 10.0;
    research::RangeGridCostModel excessiveCosts;
    excessiveCosts.entryFeeRate = 0.02;
    excessiveCosts.exitFeeRate = 0.02;
    excessiveCosts.entrySlippageRate = 0.01;
    excessiveCosts.exitSlippageRate = 0.01;
    excessiveCosts.fundingCostRate = 0.01;
    const auto costBlocked = research::buildRangeGridPlan(bounds, config, excessiveCosts);
    if (costBlocked.eligible || !costBlocked.levels.empty()) return 5;
    config.minimumNetRewardRisk = 100.0;
    const auto rejected = research::buildRangeGridPlan(bounds, config, costs);
    if (rejected.eligible || !rejected.levels.empty()) return 3;
    return 0;
}


market::KlineSeries makeMinuteSeries(const std::vector<market::Candle>& candles) {
    market::KlineSeries series;
    series.symbol = "BTCUSDT"; series.interval = "1m"; series.candles = candles;
    return series;
}
market::Candle minute(std::int64_t index, double open, double high, double low, double close) {
    market::Candle c;
    c.openTimeMs = index * 60000; c.closeTimeMs = c.openTimeMs + 59999;
    c.open = open; c.high = high; c.low = low; c.close = close; c.volume = 1.0;
    return c;
}
research::RangeGridPlan oneLongPlan(double quantity = 0.1) {
    research::RangeGridPlan plan; plan.eligible = true;
    plan.levels.push_back({true, 100.0, 110.0, 95.0, quantity});
    return plan;
}
int testSimulatorTargetAndStopPriority() {
    research::RangeGridSimulator simulator;
    const auto plan = oneLongPlan();
    auto bars = makeMinuteSeries({
        minute(0, 102.0, 103.0, 101.0, 102.0),
        minute(1, 101.0, 105.0, 99.0, 104.0),
        minute(2, 104.0, 111.0, 103.0, 110.0)});
    auto result = simulator.run(bars, plan, {true, true, true});
    if (!result.valid || result.fills != 1 || result.targetExits != 1 ||
        result.stopExits != 0 || result.finalEquity <= result.initialEquity) return 1;
    bars = makeMinuteSeries({
        minute(0, 102.0, 103.0, 101.0, 102.0),
        minute(1, 101.0, 111.0, 94.0, 105.0)});
    result = simulator.run(bars, plan, {true, true});
    if (!result.valid || result.fills != 1 || result.stopExits != 1 ||
        result.targetExits != 0) return 2;
    return 0;
}
int testSimulatorRegimeUnwindAndCancel() {
    research::RangeGridPlan plan; plan.eligible = true;
    plan.levels.push_back({true, 100.0, 110.0, 95.0, 0.1});
    plan.levels.push_back({false, 110.0, 100.0, 115.0, 0.1});
    const auto bars = makeMinuteSeries({
        minute(0, 102.0, 103.0, 101.0, 102.0),
        minute(1, 101.0, 105.0, 99.0, 103.0),
        minute(2, 104.0, 106.0, 103.0, 105.0)});
    research::RangeGridSimulator simulator;
    const auto result = simulator.run(bars, plan, {true, true, false});
    if (!result.valid || result.fills != 1 || result.cancelledOrders != 1 ||
        result.regimeUnwinds != 1) return 1;
    return 0;
}

int testSimulatorTakeProfitRearmAndLifecycleLatch() {
    research::RangeGridSimulator simulator;
    const auto plan = oneLongPlan(0.1);
    const auto bars = makeMinuteSeries({
        minute(0, 102.0, 103.0, 101.0, 102.0),
        minute(1, 101.0, 103.0, 99.0, 101.0),
        minute(2, 104.0, 111.0, 103.0, 110.0),
        minute(3, 101.0, 103.0, 99.0, 101.0),
        minute(4, 101.0, 103.0, 99.0, 101.0),
        minute(5, 101.0, 103.0, 100.0, 101.0),
        minute(6, 101.0, 103.0, 99.0, 101.0)});
    research::RangeGridSimulationConfig config;
    config.rearmAfterTakeProfit = true;
    config.rearmCooldownBars = 1;
    const auto result = simulator.run(
        bars, plan, {true, true, true, true, true, false, true}, {}, config);
    const auto rearmed = std::count_if(result.ledger.begin(), result.ledger.end(),
        [](const research::RangeGridLedgerEvent& e) {
            return e.type == research::RangeGridEventType::OrderRearmed;
        });
    if (!result.valid || result.fills != 2 || result.targetExits != 1 ||
        result.regimeUnwinds != 1 || rearmed != 1) return 1;
    return 0;
}

int testSimulatorAggregateRiskLimit() {
    research::RangeGridSimulator simulator;
    const auto plan = oneLongPlan(20.0);
    const auto bars = makeMinuteSeries({
        minute(0, 101.0, 102.0, 99.0, 101.0),
        minute(1, 101.0, 102.0, 99.0, 101.0)});
    const auto result = simulator.run(bars, plan, {true, true});
    if (!result.valid || result.fills != 0 || result.rejectedOrders != 1) return 1;
    return 0;
}

int testSimulatorSameSideInventoryCapWaitsThenFills() {
    research::RangeGridPlan plan;
    plan.eligible = true;
    plan.levels.push_back({true, 100.0, 110.0, 95.0, 0.1});
    plan.levels.push_back({true, 98.0, 110.0, 93.0, 0.1});
    const auto bars = makeMinuteSeries({
        minute(0, 102.0, 103.0, 101.0, 102.0),
        minute(1, 101.0, 103.0, 97.0, 100.0),
        minute(2, 104.0, 111.0, 103.0, 110.0),
        minute(3, 101.0, 103.0, 97.0, 100.0),
        minute(4, 100.0, 102.0, 99.0, 101.0)});
    research::RangeGridSimulationConfig config;
    config.maxSameSideOpenLevels = 1;
    config.maxSameSideNotionalFraction = 1.0;
    research::RangeGridSimulator simulator;
    const auto result = simulator.run(bars, plan,
        {true, true, true, true, true}, {}, config);
    const auto blocked = std::count_if(result.ledger.begin(), result.ledger.end(),
        [](const research::RangeGridLedgerEvent& e) {
            return e.type == research::RangeGridEventType::OrderBlocked &&
                   e.reason == "same_side_inventory_cap_waiting";
        });
    const auto placed = std::count_if(result.ledger.begin(), result.ledger.end(),
        [](const research::RangeGridLedgerEvent& e) {
            return e.type == research::RangeGridEventType::OrderPlaced &&
                   e.reason == "initial_grid_order";
        });
    if (!result.valid || result.fills != 2 || blocked != 1 || placed != 2) return 1;
    return 0;
}

int testSimulatorRejectsFundingOutsideReplayWindow() {
    research::RangeGridSimulator simulator;
    const auto plan = oneLongPlan(0.1);
    const auto bars = makeMinuteSeries({
        minute(10, 102.0, 103.0, 101.0, 102.0),
        minute(11, 101.0, 103.0, 99.0, 101.0)});
    const std::vector<research::RangeGridFundingEvent> funding = {
        {0, 100.0, 0.0001}
    };
    const auto result = simulator.run(bars, plan, {true, true}, funding);
    if (result.valid || result.error != "invalid_or_unaligned_funding_event")
        return 1;
    return 0;
}

int testSimulatorRejectsFundingInsideMinuteBar() {
    research::RangeGridSimulator simulator;
    const auto plan = oneLongPlan(0.1);
    const auto bars = makeMinuteSeries({
        minute(10, 102.0, 103.0, 101.0, 102.0),
        minute(11, 101.0, 103.0, 99.0, 101.0)});
    const std::vector<research::RangeGridFundingEvent> funding = {
        {630000, 100.0, 0.0001}
    };
    const auto result = simulator.run(bars, plan, {true, true}, funding);
    if (result.valid || result.error != "invalid_or_unaligned_funding_event")
        return 1;
    return 0;
}


int testExecutionTimelineUsesOnlyClosedSourceBars() {
    market::KlineSeries minuteBars = makeMinuteSeries({
        minute(14, 100.0, 101.0, 99.0, 100.0),
        minute(15, 100.0, 101.0, 99.0, 100.0),
        minute(29, 100.0, 101.0, 99.0, 100.0),
        minute(30, 100.0, 101.0, 99.0, 100.0),
        minute(59, 100.0, 101.0, 99.0, 100.0),
        minute(60, 100.0, 101.0, 99.0, 100.0)});
    market::KlineSeries m15;
    m15.symbol = "BTCUSDT"; m15.interval = "15m";
    for (int i = 0; i < 2; ++i) {
        market::Candle c;
        c.openTimeMs = static_cast<std::int64_t>(i) * 900000;
        c.closeTimeMs = c.openTimeMs + 899999;
        c.open = 100.0; c.high = 101.0; c.low = 99.0;
        c.close = 100.0; c.volume = 1.0;
        m15.candles.push_back(c);
    }
    market::KlineSeries h1;
    h1.symbol = "BTCUSDT"; h1.interval = "1h";
    market::Candle h;
    h.openTimeMs = 0; h.closeTimeMs = 3599999;
    h.open = 100.0; h.high = 101.0; h.low = 99.0;
    h.close = 100.0; h.volume = 1.0;
    h1.candles.push_back(h);

    std::vector<research::RangeGridExecutionContext> timeline;
    std::string error;
    const auto regimes = std::vector<market::Regime>{
        market::Regime::Range, market::Regime::Uptrend};
    if (!research::buildRangeGridExecutionTimeline(
            minuteBars, m15, h1, regimes, timeline, &error)) return 1;
    if (timeline.size() != minuteBars.candles.size()) return 2;
    if (timeline[0].closedM15Index != research::RangeGridExecutionContext::unavailableIndex ||
        timeline[0].rangeActive) return 3;
    if (timeline[1].closedM15Index != 0 || !timeline[1].rangeActive) return 4;
    if (timeline[3].closedM15Index != 1 || timeline[3].rangeActive) return 5;
    if (timeline[4].closedH1Index != research::RangeGridExecutionContext::unavailableIndex)
        return 6;
    if (timeline[5].closedH1Index != 0) return 7;
    return 0;
}


int testPlanLifecyclePreservesOpenInventoryAcrossUpdates() {
    research::RangeGridPlan first;
    first.eligible = true;
    first.levels = {
        {true, 95.0, 110.0, 90.0, 0.001},
        {false, 105.0, 90.0, 110.0, 0.001}
    };
    research::RangeGridPlan second;
    second.eligible = true;
    second.levels = {
        {true, 95.0, 110.0, 90.0, 0.001},
        {false, 106.0, 90.0, 111.0, 0.001}
    };
    research::RangeGridPlanLifecycle lifecycle;
    const auto initial = lifecycle.update(first, true, 0, 0);
    if (!initial.accepted || lifecycle.pendingOrderCount() != 2) return 1;
    const auto longId = lifecycle.orders().front().id;
    if (!lifecycle.markFilled(longId, 1, 60000)) return 2;

    const auto revised = lifecycle.update(second, true, 60, 3600000);
    if (!revised.accepted || lifecycle.openPositionCount() != 1 ||
        lifecycle.pendingOrderCount() != 1) return 3;
    const auto preserved = std::find_if(lifecycle.orders().begin(), lifecycle.orders().end(),
        [&](const research::RangeGridLifecycleOrder& order) {
            return order.id == longId;
        });
    if (preserved == lifecycle.orders().end() || !preserved->positionOpen ||
        preserved->level.entry != 95.0 || preserved->level.stop != 90.0 ||
        preserved->level.target != 110.0 || preserved->rearmAllowed) return 9;
    const auto cancelled = std::count_if(revised.events.begin(), revised.events.end(),
        [](const research::RangeGridLifecycleEvent& e) {
            return e.type == research::RangeGridLifecycleEventType::OrderCancelled;
        });
    const auto placed = std::count_if(revised.events.begin(), revised.events.end(),
        [](const research::RangeGridLifecycleEvent& e) {
            return e.type == research::RangeGridLifecycleEventType::OrderPlaced;
        });
    if (cancelled != 1 || placed != 1) return 4;

    const auto inactive = lifecycle.update({}, false, 61, 3660000);
    if (!inactive.accepted || !inactive.mustUnwindOpenPositions ||
        lifecycle.pendingOrderCount() != 0 || lifecycle.openPositionCount() != 1)
        return 5;
    const auto rejected = lifecycle.update(first, true, 62, 3720000);
    if (rejected.accepted || !rejected.mustUnwindOpenPositions) return 6;
    if (!lifecycle.markPositionClosed(longId, 63, 3780000)) return 7;
    const auto nextEpisode = lifecycle.update(first, true, 64, 3840000);
    if (!nextEpisode.accepted || lifecycle.openPositionCount() != 0 ||
        lifecycle.pendingOrderCount() != 2) return 8;
    return 0;
}


int testDynamicPlanScheduleUsesOnlyClosedH1AndUpdatesAtBoundaries() {
    auto h1 = makeSeries();
    h1.candles[48].high = 200.0;
    auto minutes = makeMinuteSeries({
        minute(2820, 100.0, 101.0, 99.0, 100.0),
        minute(2880, 100.0, 101.0, 99.0, 100.0),
        minute(2881, 100.0, 101.0, 99.0, 100.0),
        minute(2940, 100.0, 101.0, 99.0, 100.0)
    });
    std::vector<research::RangeGridExecutionContext> timeline(4);
    timeline[0].rangeActive = false;
    for (std::size_t i = 1; i < 4; ++i) timeline[i].rangeActive = true;
    timeline[1].closedH1Index = 47;
    timeline[2].closedH1Index = 47;
    timeline[3].closedH1Index = 48;

    research::DynamicRangeBoundsEstimator estimator({48, 14, 0.0});
    research::RangeGridPlanConfig planConfig;
    planConfig.minimumHeightAtr = 0.0;
    research::RangeGridCostModel costs;
    std::vector<research::RangeGridScheduledPlan> schedule;
    std::string error;
    if (!research::buildRangeGridPlanSchedule(minutes, h1, timeline,
            estimator, planConfig, costs, schedule, &error)) return 1;
    if (schedule.size() != 3) return 2;
    if (schedule[0].executionBarIndex != 0 || schedule[0].rangeActive) return 3;
    if (schedule[1].executionBarIndex != 1 || schedule[1].closedH1Index != 47 ||
        !schedule[1].rangeActive || !schedule[1].bounds.valid) return 4;
    if (schedule[1].bounds.resistance >= 200.0) return 5;
    if (schedule[2].executionBarIndex != 3 || schedule[2].closedH1Index != 48 ||
        schedule[2].bounds.resistance != 200.0) return 6;
    timeline[1].closedH1Index = 48;
    if (research::buildRangeGridPlanSchedule(minutes, h1, timeline,
            estimator, planConfig, costs, schedule, &error) ||
        error != "dynamic_grid_schedule_uses_unclosed_h1_candle") return 7;
    return 0;
}


int testDynamicSimulatorRejectsInvalidPlanGeometry() {
    const auto bars = makeMinuteSeries({
        minute(0, 102.0, 103.0, 101.0, 102.0)
    });
    research::RangeGridPlan invalid;
    invalid.eligible = true;
    invalid.levels.push_back({true, 100.0, 110.0, 101.0, 0.1});
    research::RangeGridScheduledPlan update;
    update.executionBarIndex = 0;
    update.executionTimeMs = bars.candles[0].openTimeMs;
    update.rangeActive = true;
    update.plan = invalid;
    research::DynamicRangeGridSimulator simulator;
    const auto result = simulator.run(bars, {update});
    if (result.valid || result.error != "invalid_dynamic_grid_plan_level")
        return 1;
    return 0;
}

int testDynamicSimulatorPreservesInventoryAndFundingAcrossPlanRevisions() {
    auto bars = makeMinuteSeries({
        minute(0, 105.0, 106.0, 104.0, 105.0),
        minute(1, 101.0, 102.0, 99.0, 101.0),
        minute(2, 105.0, 109.0, 104.0, 108.0),
        minute(3, 105.0, 109.0, 104.0, 108.0),
        minute(4, 106.0, 108.0, 105.0, 107.0)
    });
    research::RangeGridPlan first;
    first.eligible = true;
    first.levels.push_back({true, 100.0, 120.0, 80.0, 0.1});
    research::RangeGridPlan revised;
    revised.eligible = true;
    revised.levels.push_back({false, 110.0, 90.0, 125.0, 0.1});

    std::vector<research::RangeGridScheduledPlan> schedule(3);
    schedule[0].executionBarIndex = 0;
    schedule[0].executionTimeMs = bars.candles[0].openTimeMs;
    schedule[0].rangeActive = true;
    schedule[0].plan = first;
    schedule[1].executionBarIndex = 2;
    schedule[1].executionTimeMs = bars.candles[2].openTimeMs;
    schedule[1].rangeActive = true;
    schedule[1].plan = revised;
    schedule[2].executionBarIndex = 4;
    schedule[2].executionTimeMs = bars.candles[4].openTimeMs;
    schedule[2].rangeActive = false;

    const std::vector<research::RangeGridFundingEvent> funding = {
        {bars.candles[3].openTimeMs, 100.0, 0.001}
    };
    research::RangeGridSimulationConfig config;
    config.takerFeeRate = 0.0;
    config.slippageBps = 0.0;
    research::DynamicRangeGridSimulator simulator;
    const auto result = simulator.run(bars, schedule, funding, config);
    if (!result.valid || result.fills != 1 || result.regimeUnwinds != 1 ||
        result.cancelledOrders != 1 || result.totalFunding >= 0.0) return 1;
    const auto unwind = std::find_if(result.ledger.begin(), result.ledger.end(),
        [](const research::RangeGridLedgerEvent& e) {
            return e.type == research::RangeGridEventType::RegimeUnwind;
        });
    if (unwind == result.ledger.end() || std::abs(unwind->price - 106.0) > 1e-9 ||
        std::abs(unwind->funding - result.totalFunding) > 1e-9) return 2;
    if (std::abs(result.finalEquity - (config.initialEquity + 0.1 * 6.0 +
                                      result.totalFunding)) > 1e-8) return 3;
    return 0;
}

}


int testDynamicGridWalkForwardRunsIndependentOosFold() {
    market::KlineSeries m1{"BTCUSDT", "1m", {}};
    market::KlineSeries m15{"BTCUSDT", "15m", {}};
    market::KlineSeries h1{"BTCUSDT", "1h", {}};
    const std::int64_t hour = 3600000;
    for (int i = 0; i < 196; ++i) {
        market::Candle c;
        c.openTimeMs = static_cast<std::int64_t>(i) * 15 * 60000;
        c.closeTimeMs = c.openTimeMs + 15 * 60000 - 1;
        c.open = c.close = 100.0; c.high = 101.0; c.low = 99.0; c.volume = 1.0;
        m15.candles.push_back(c);
    }
    for (int i = 0; i < 48; ++i) {
        market::Candle c;
        c.openTimeMs = static_cast<std::int64_t>(i) * hour;
        c.closeTimeMs = c.openTimeMs + hour - 1;
        c.open = c.close = 100.0;
        c.high = i == 0 ? 110.0 : 105.0;
        c.low = i == 0 ? 90.0 : 95.0;
        c.volume = 1.0;
        h1.candles.push_back(c);
    }
    for (int i = 0; i < 60; ++i) {
        market::Candle c;
        c.openTimeMs = 48 * hour + static_cast<std::int64_t>(i) * 60000;
        c.closeTimeMs = c.openTimeMs + 59999;
        c.open = c.close = 100.0; c.high = 102.0; c.low = 98.0; c.volume = 1.0;
        m1.candles.push_back(c);
    }
    research::RegimeWalkForwardResult regimes;
    regimes.valid = true;
    research::RegimeWalkForwardFold regimeFold;
    regimeFold.testStart = 192;
    regimeFold.testEnd = 196;
    regimeFold.testRegimes.assign(196, market::Regime::Range);
    regimes.ledger.push_back(regimeFold);
    research::DynamicRangeGridWalkForwardConfig config;
    config.bounds = {48, 14, 2.0};
    config.plan.intervals = 10;
    config.plan.minimumHeightAtr = 2.0;
    config.plan.minimumEligibleLevels = 2;
    std::vector<research::FundingEvent> fundingHistory{
        {24 * hour, 100.0, 0.0001},
        {32 * hour, 100.0, 0.0001},
        {40 * hour, 100.0, 0.0001}
    };
    const auto result = research::DynamicRangeGridWalkForwardBacktest{}.run(
        m1, m15, h1, fundingHistory, regimes, config);
    if (!result.valid || result.folds != 1 || result.fills != 0) return 1;
    if (std::abs(result.initialEquity - 10000.0) > 1e-9 ||
        std::abs(result.finalEquity - 10000.0) > 1e-9) return 2;
    if (result.ledger.size() != 1 ||
        result.ledger.front().testStart != 192 ||
        result.ledger.front().testEnd != 196) return 3;
    return 0;
}

int main() {
    if (const int rc = testCausalClosedPrefix()) {
        std::cerr << "testCausalClosedPrefix failed: " << rc << "\n"; return 1;
    }
    if (const int rc = testInsufficientHistoryAndHeightGate()) {
        std::cerr << "testInsufficientHistoryAndHeightGate failed: " << rc << "\n"; return 1;
    }
    if (const int rc = testPerLevelNetRR()) {
        std::cerr << "testPerLevelNetRR failed: " << rc << "\n"; return 1;
    }
    if (const int rc = testGridPlanFiltersEachLevelByNetRR()) {
        std::cerr << "testGridPlanFiltersEachLevelByNetRR failed: " << rc << "\\n"; return 1;
    }
    if (const int rc = testSimulatorTargetAndStopPriority()) {
        std::cerr << "testSimulatorTargetAndStopPriority failed: " << rc << "\\n"; return 1;
    }
    if (const int rc = testSimulatorRegimeUnwindAndCancel()) {
        std::cerr << "testSimulatorRegimeUnwindAndCancel failed: " << rc << "\\n"; return 1;
    }
    if (const int rc = testSimulatorTakeProfitRearmAndLifecycleLatch()) {
        std::cerr << "testSimulatorTakeProfitRearmAndLifecycleLatch failed: " << rc << "\\n";
        return 1;
    }
    if (const int rc = testSimulatorAggregateRiskLimit()) {
        std::cerr << "testSimulatorAggregateRiskLimit failed: " << rc << "\\n"; return 1;
    }
    if (const int rc = testSimulatorSameSideInventoryCapWaitsThenFills()) {
        std::cerr << "testSimulatorSameSideInventoryCapWaitsThenFills failed: " << rc << "\\n";
        return 1;
    }
    if (const int rc = testSimulatorRejectsFundingOutsideReplayWindow()) {
        std::cerr << "testSimulatorRejectsFundingOutsideReplayWindow failed: " << rc << "\n";
        return 1;
    }
    if (const int rc = testSimulatorRejectsFundingInsideMinuteBar()) {
        std::cerr << "testSimulatorRejectsFundingInsideMinuteBar failed: " << rc << "\n";
        return 1;
    }
    if (const int rc = testExecutionTimelineUsesOnlyClosedSourceBars()) {
        std::cerr << "testExecutionTimelineUsesOnlyClosedSourceBars failed: " << rc << "\\n";
        return 1;
    }
    if (const int rc = testPlanLifecyclePreservesOpenInventoryAcrossUpdates()) {
        std::cerr << "testPlanLifecyclePreservesOpenInventoryAcrossUpdates failed: " << rc << "\\n";
        return 1;
    }
    if (const int rc = testDynamicPlanScheduleUsesOnlyClosedH1AndUpdatesAtBoundaries()) {
        std::cerr << "testDynamicPlanScheduleUsesOnlyClosedH1AndUpdatesAtBoundaries failed: " << rc << "\\n";
        return 1;
    }
    if (const int rc = testDynamicSimulatorRejectsInvalidPlanGeometry()) {
        std::cerr << "testDynamicSimulatorRejectsInvalidPlanGeometry failed: " << rc << "\\n";
        return 1;
    }
    if (const int rc = testDynamicSimulatorPreservesInventoryAndFundingAcrossPlanRevisions()) {
        std::cerr << "testDynamicSimulatorPreservesInventoryAndFundingAcrossPlanRevisions failed: " << rc << "\\n";
        return 1;
    }
    if (const int rc = testDynamicGridWalkForwardRunsIndependentOosFold()) {
        std::cerr << "testDynamicGridWalkForwardRunsIndependentOosFold failed: " << rc << "\\n";
        return 1;
    }
    std::cout << "dynamic_range_grid_tests: PASS\n";
    return 0;
}
