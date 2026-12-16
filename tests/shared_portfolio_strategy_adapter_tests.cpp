#include "research/SharedPortfolioStrategyAdapter.h"

#include <iostream>

namespace {
market::KlineSeries minuteSeries(std::size_t count) {
    market::KlineSeries s; s.symbol = "BTCUSDT"; s.interval = "1m";
    for (std::size_t i = 0; i < count; ++i) {
        const auto open = static_cast<std::int64_t>(i) * 60000;
        s.candles.push_back({open, open + 59999, 100.0, 101.0, 99.0, 100.0, 1.0});
    }
    return s;
}
}

int main() {
    auto minute = minuteSeries(40);
    market::KlineSeries m15; m15.symbol = "BTCUSDT"; m15.interval = "15m";
    m15.candles = {
        {0, 899999, 100.0, 101.0, 99.0, 100.0, 15.0},
        {900000, 1799999, 100.0, 102.0, 99.0, 101.0, 15.0}
    };
    std::vector<market::Regime> regimes{
        market::Regime::Range, market::Regime::Uptrend
    };
    std::vector<research::BacktestSignal> up(2), down(2);
    up[1].valid = true; up[1].side = research::TradeSide::Long;
    up[1].signalClose = 101.0; up[1].stopPrice = 99.0;
    up[1].targetPrice = 106.0; up[1].riskMultiplier = 1.0;

    research::RangeGridPlan firstPlan; firstPlan.eligible = true;
    firstPlan.levels.push_back({true, 99.0, 104.0, 97.0, 0.01});
    research::RangeGridPlan nextPlan; nextPlan.eligible = true;
    nextPlan.levels.push_back({false, 102.0, 98.0, 104.0, 0.01});
    std::vector<research::RangeGridScheduledPlan> schedule{
        {0, 0, 0, true, {}, firstPlan},
        {5, 300000, 0, true, {}, nextPlan}
    };

    const auto adapted = research::SharedPortfolioStrategyAdapter{}.build(
        minute, m15, regimes, up, down, schedule, 10000.0, 0.01);
    if (!adapted.valid || adapted.trendOrders != 1 || adapted.gridOrders != 2)
        return 1;
    if (adapted.orders.size() != 3 || adapted.orders[0].activationBar != 0 ||
        adapted.orders[0].expiryBar != 5 || !adapted.orders[0].rangeOnly)
        return 2;
    if (adapted.orders.back().sleeve != research::SharedPortfolioSleeve::Trend ||
        adapted.orders.back().activationBar != 30 ||
        adapted.regimes.empty() || adapted.regimes.front().executionBar != 0 ||
        adapted.regimes.front().regime != market::Regime::Range)
        return 3;

    auto invalidRegimes = regimes;
    invalidRegimes[0] = static_cast<market::Regime>(99);
    const auto invalid = research::SharedPortfolioStrategyAdapter{}.build(
        minute, m15, invalidRegimes, up, down, schedule);
    if (invalid.valid) return 4;

    // OOS slice begins after the first M15 candle: seed its last closed
    // regime at bar zero and ignore older warm-up regime decisions.
    auto slicedMinute = minuteSeries(40);
    slicedMinute.candles.erase(slicedMinute.candles.begin(),
                               slicedMinute.candles.begin() + 15);
    const auto sliced = research::SharedPortfolioStrategyAdapter{}.build(
        slicedMinute, m15, regimes, up, down, {}, 10000.0, 0.01);
    if (!sliced.valid || sliced.trendOrders != 1 ||
        sliced.orders.front().activationBar != 15 ||
        sliced.regimes.empty() || sliced.regimes.front().executionBar != 0 ||
        sliced.regimes.front().regime != market::Regime::Range)
        return 5;

    std::cout << "shared portfolio strategy adapter tests passed\n";
    return 0;
}
