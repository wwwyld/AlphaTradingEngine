#include "research/DynamicRangeGrid.h"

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
    config.minimumNetRewardRisk = 100.0;
    const auto rejected = research::buildRangeGridPlan(bounds, config, costs);
    if (rejected.eligible || !rejected.levels.empty()) return 3;
    return 0;
}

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
    std::cout << "dynamic_range_grid_tests: PASS\n";
    return 0;
}
