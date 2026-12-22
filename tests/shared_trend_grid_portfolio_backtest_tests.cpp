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
        traded.execution.totalSlippage <= 0.0 ||
        traded.execution.finalEquity <= config.initialEquity)
        return 3;

    // End-to-end range grid limit fill, shared funding settlement and TP.
    auto gridMinute = minute;
    gridMinute.candles[5].high = 131.0;
    research::RangeGridScheduledPlan gridRevision;
    gridRevision.executionBarIndex = 0;
    gridRevision.executionTimeMs = gridMinute.candles[0].openTimeMs;
    gridRevision.rangeActive = true;
    gridRevision.plan.eligible = true;
    research::RangeGridLevelCandidate gridLevel;
    gridLevel.isLong = true;
    gridLevel.entry = 100.0;
    gridLevel.stop = 90.0;
    gridLevel.target = 130.0;
    gridLevel.quantity = 0.001;
    gridRevision.plan.levels.push_back(gridLevel);
    const std::vector<research::RangeGridScheduledPlan> gridSchedule{gridRevision};
    const std::vector<research::SharedPortfolioFundingPoint> funding{
        {120000, 100.0, 0.001}
    };
    const auto gridded = research::SharedTrendGridPortfolioBacktest{}.run(
        gridMinute, m15, regimes, up, down, gridSchedule, funding, config);
    if (!gridded.valid || gridded.adapted.gridOrders != 1 ||
        gridded.execution.acceptedEntries != 1 ||
        gridded.execution.trades.size() != 1 ||
        gridded.execution.trades.front().sleeve != research::SharedPortfolioSleeve::DynamicGrid ||
        gridded.execution.trades.front().exitReason != "take_profit" ||
        gridded.execution.totalFunding >= 0.0 ||
        gridded.execution.totalFees <= 0.0 ||
        gridded.execution.totalSlippage <= 0.0 ||
        gridded.execution.trades.front().netPnl <= 0.0)
        return 4;

    // A delayed original stop ignores an early touch and activates after 240
    // executable 1m bars. The optional emergency guard remains active meanwhile.
    market::KlineSeries delayBars;
    delayBars.symbol = "BTCUSDT";
    delayBars.interval = "1m";
    for (int i = 0; i < 300; ++i) {
        const auto open = static_cast<std::int64_t>(i) * 60000;
        delayBars.candles.push_back(
            {open, open + 59999, 100.0, 101.0, 99.0, 100.0, 1.0});
    }
    delayBars.candles[10].low = 90.0;
    delayBars.candles[241].low = 90.0;
    research::SharedPortfolioEntryOrder delayLong;
    delayLong.orderId = 51;
    delayLong.activationBar = 1;
    delayLong.sleeve = research::SharedPortfolioSleeve::Trend;
    delayLong.side = research::SharedPortfolioSide::Long;
    delayLong.requestedQuantity = 0.001;
    delayLong.stopPrice = 95.0;
    const std::vector<research::SharedPortfolioEntryOrder> delayLongOrders{delayLong};
    const std::vector<research::SharedPortfolioRegimePoint> upRegime{
        {0, market::Regime::Uptrend}
    };
    auto delayConfig = config;
    delayConfig.trendStopActivationDelayMinutes = 240;
    const auto delayed = research::SharedTrendGridPortfolioExecution{}.run(
        delayBars, delayLongOrders, upRegime, {}, delayConfig);
    if (!delayed.valid || delayed.trades.size() != 1 ||
        delayed.trades.front().exitReason != "stop_loss" ||
        delayed.trades.front().exitBar != 241)
        return 5;

    auto guardConfig = delayConfig;
    guardConfig.trendStopDelayEmergencyRiskMultiple = 1.5;
    const auto guarded = research::SharedTrendGridPortfolioExecution{}.run(
        delayBars, delayLongOrders, upRegime, {}, guardConfig);
    if (!guarded.valid || guarded.trades.size() != 1 ||
        guarded.trades.front().exitReason != "delay_emergency_stop" ||
        guarded.trades.front().exitBar != 10)
        return 6;

    market::KlineSeries shortDelayBars = delayBars;
    for (auto& candle : shortDelayBars.candles) {
        candle.high = 101.0;
        candle.low = 99.0;
    }
    shortDelayBars.candles[10].high = 110.0;
    shortDelayBars.candles[241].high = 110.0;
    auto delayShort = delayLong;
    delayShort.orderId = 52;
    delayShort.side = research::SharedPortfolioSide::Short;
    delayShort.stopPrice = 105.0;
    const std::vector<research::SharedPortfolioEntryOrder> delayShortOrders{delayShort};
    const std::vector<research::SharedPortfolioRegimePoint> downRegime{
        {0, market::Regime::Downtrend}
    };
    const auto delayedShort = research::SharedTrendGridPortfolioExecution{}.run(
        shortDelayBars, delayShortOrders, downRegime, {}, delayConfig);
    if (!delayedShort.valid || delayedShort.trades.size() != 1 ||
        delayedShort.trades.front().exitReason != "stop_loss" ||
        delayedShort.trades.front().exitBar != 241)
        return 7;
    const auto guardedShort = research::SharedTrendGridPortfolioExecution{}.run(
        shortDelayBars, delayShortOrders, downRegime, {}, guardConfig);
    if (!guardedShort.valid || guardedShort.trades.size() != 1 ||
        guardedShort.trades.front().exitReason != "delay_emergency_stop" ||
        guardedShort.trades.front().exitBar != 10)
        return 8;

    // Trailing profit activates only after the prior fully completed 1m bar has
    // reached +1R, then protects +0.5R with no same-bar look-ahead.
    market::KlineSeries trailBars;
    trailBars.symbol = "BTCUSDT";
    trailBars.interval = "1m";
    for (int i = 0; i < 5; ++i) {
        const auto open = static_cast<std::int64_t>(i) * 60000;
        trailBars.candles.push_back(
            {open, open + 59999, 100.0, 101.0, 99.0, 100.0, 1.0});
    }
    trailBars.candles[2].high = 106.0;
    trailBars.candles[2].low = 100.0;
    trailBars.candles[2].close = 104.0;
    trailBars.candles[3].open = 104.0;
    trailBars.candles[3].high = 105.0;
    trailBars.candles[3].low = 103.0;
    trailBars.candles[3].close = 104.0;
    auto trailOrder = delayLong;
    trailOrder.orderId = 61;
    trailOrder.stopPrice = 95.0;
    trailOrder.targetPrice = 120.0;
    const std::vector<research::SharedPortfolioEntryOrder> trailOrders{trailOrder};
    auto trailConfig = config;
    trailConfig.trendTrailingLongActivationR = 1.0;
    trailConfig.trendTrailingLongDistanceR = 0.5;
    const auto trailed = research::SharedTrendGridPortfolioExecution{}.run(
        trailBars, trailOrders, upRegime, {}, trailConfig);
    if (!trailed.valid) { std::cerr << "trailing test invalid: " << trailed.error << "\\n"; return 9; }
    if (trailed.trades.size() != 1) { std::cerr << "trailing trade count: " << trailed.trades.size() << "\\n"; return 10; }
    if (trailed.trades.front().exitReason != "trailing_take_profit") {
        std::cerr << "trailing exit reason: " << trailed.trades.front().exitReason << "\\n";
        return 11;
    }
    if (trailed.trades.front().exitBar != 3) {
        std::cerr << "trailing exit bar: " << trailed.trades.front().exitBar << "\\n";
        return 12;
    }
    if (trailed.trades.front().netPnl <= 0.0) {
        std::cerr << "trailing net pnl: " << trailed.trades.front().netPnl << "\\n";
        return 13;
    }

    // A long-only trailing override must not affect a short position.
    auto noShortTrail = delayShort;
    noShortTrail.orderId = 62;
    noShortTrail.stopPrice = 105.0;
    noShortTrail.targetPrice = 80.0;
    auto shortTrailBars = trailBars;
    shortTrailBars.candles[2].high = 100.0;
    shortTrailBars.candles[2].low = 94.0;
    shortTrailBars.candles[2].close = 96.0;
    shortTrailBars.candles[3].open = 96.0;
    shortTrailBars.candles[3].high = 97.0;
    shortTrailBars.candles[3].low = 95.0;
    shortTrailBars.candles[3].close = 96.0;
    const std::vector<research::SharedPortfolioEntryOrder> shortTrailOrders{noShortTrail};
    const auto shortUnaffected = research::SharedTrendGridPortfolioExecution{}.run(
        shortTrailBars, shortTrailOrders, downRegime, {}, trailConfig);
    if (!shortUnaffected.valid || shortUnaffected.trades.size() != 1 ||
        shortUnaffected.trades.front().exitReason == "trailing_take_profit")
        return 14;

    auto shortOnlyTrailConfig = config;
    shortOnlyTrailConfig.trendTrailingShortActivationR = 1.0;
    shortOnlyTrailConfig.trendTrailingShortDistanceR = 0.5;
    const auto shortTrailed = research::SharedTrendGridPortfolioExecution{}.run(
        shortTrailBars, shortTrailOrders, downRegime, {}, shortOnlyTrailConfig);
    if (!shortTrailed.valid || shortTrailed.trades.size() != 1 ||
        shortTrailed.trades.front().exitReason != "trailing_take_profit" ||
        shortTrailed.trades.front().exitBar != 3 ||
        shortTrailed.trades.front().netPnl <= 0.0)
        return 15;

    std::cout << "shared trend-grid portfolio backtest tests passed\n";
    return 0;
}
