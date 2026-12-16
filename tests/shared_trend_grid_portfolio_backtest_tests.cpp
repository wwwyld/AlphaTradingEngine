#include "research/SharedTrendGridPortfolioBacktest.h"

#include <iostream>

int main() {
    market::KlineSeries minute;
    minute.symbol = "BTCUSDT";
    minute.interval = "1m";
    for (int i = 0; i < 40; ++i) {
        const auto open = static_cast<std::int64_t>(i) * 60000;
        minute.candles.push_back({open, open + 59999, 100.0, 101.0, 99.0, 100.0, 1.0});
    }

    market::KlineSeries m15;
    m15.symbol = "BTCUSDT";
    m15.interval = "15m";
    m15.candles = {
        {0, 899999, 100.0, 101.0, 99.0, 100.0, 15.0},
        {900000, 1799999, 100.0, 101.0, 99.0, 100.0, 15.0}
    };
    const std::vector<market::Regime> regimes{
        market::Regime::Range, market::Regime::Range
    };
    const std::vector<research::BacktestSignal> up(2), down(2);
    const std::vector<research::RangeGridScheduledPlan> noGrid;

    research::SharedPortfolioExecutionConfig config;
    config.initialEquity = 10000.0;
    config.maxRiskFraction = 0.01;
    config.maxGrossLeverage = 1.0;
    const auto result = research::SharedTrendGridPortfolioBacktest{}.run(
        minute, m15, regimes, up, down, noGrid, {}, config);
    if (!result.valid || !result.execution.valid ||
        result.execution.initialEquity != 10000.0 ||
        result.execution.finalEquity != 10000.0 ||
        result.adapted.trendOrders != 0 || result.adapted.gridOrders != 0)
        return 1;

    auto invalidRegimes = regimes;
    invalidRegimes[0] = static_cast<market::Regime>(99);
    const auto rejected = research::SharedTrendGridPortfolioBacktest{}.run(
        minute, m15, invalidRegimes, up, down, noGrid, {}, config);
    if (rejected.valid || rejected.error != "invalid_m15_regime_value")
        return 2;

    // End-to-end causal trend signal -> next 1m open -> shared execution -> TP.
    auto trendRegimes = regimes;
    trendRegimes[1] = market::Regime::Uptrend;
    auto trendUp = up;
    trendUp[1].valid = true;
    trendUp[1].side = research::TradeSide::Long;
    trendUp[1].signalClose = 100.0;
    trendUp[1].stopPrice = 95.0;
    trendUp[1].targetPrice = 110.0;
    trendUp[1].riskMultiplier = 1.0;
    minute.candles[35].high = 111.0;
    const auto traded = research::SharedTrendGridPortfolioBacktest{}.run(
        minute, m15, trendRegimes, trendUp, down, noGrid, {}, config);
    if (!traded.valid || !traded.execution.valid ||
        traded.adapted.trendOrders != 1 || traded.execution.acceptedEntries != 1 ||
        traded.execution.trades.size() != 1 ||
        traded.execution.trades.front().sleeve != research::SharedPortfolioSleeve::Trend ||
        traded.execution.trades.front().exitReason != "take_profit" ||
        traded.execution.trades.front().netPnl <= 0.0 ||
        traded.execution.totalFees <= 0.0 ||
        traded.execution.finalEquity <= config.initialEquity)
        return 3;

    std::cout << "shared trend-grid portfolio backtest tests passed\n";
    return 0;
}
