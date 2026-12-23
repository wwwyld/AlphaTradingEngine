#include "research/SharedTrendGridPortfolioExecution.h"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace {
market::KlineSeries bars() {
    market::KlineSeries s; s.symbol = "BTCUSDT"; s.interval = "1m";
    s.candles = {
        {0, 59999, 100.0, 101.0, 99.0, 100.0, 1.0},
        {60000, 119999, 100.0, 102.0, 99.0, 101.0, 1.0},
        {120000, 179999, 101.0, 103.0, 100.0, 102.0, 1.0},
        {180000, 239999, 102.0, 103.0, 99.0, 100.0, 1.0}
    };
    return s;
}
bool near(double a, double b, double tol=1e-8) { return std::abs(a-b) <= tol; }
}

int main() {
    research::SharedPortfolioExecutionConfig cfg;
    cfg.initialEquity = 10000.0;
    cfg.maxRiskFraction = 0.01;
    cfg.maxGrossLeverage = 1.0;
    cfg.takerFeeRate = 0.0;
    cfg.slippageBps = 0.0;

    // Trend enters first and consumes 60 USDT stop risk. The range grid then
    // receives only the remaining 40 USDT from the same account.
    std::vector<research::SharedPortfolioEntryOrder> orders{
        {1, 0, research::SharedPortfolioSleeve::Trend,
         research::SharedPortfolioSide::Long,
         research::SharedPortfolioOrderKind::MarketAtOpen, 20.0, 0.0, 97.0, 110.0, false},
        {2, 1, research::SharedPortfolioSleeve::DynamicGrid,
         research::SharedPortfolioSide::Long,
         research::SharedPortfolioOrderKind::Limit, 50.0, 100.0, 98.0, 105.0, true}
    };
    std::vector<research::SharedPortfolioRegimePoint> regimes{
        {0, market::Regime::Range}, {1, market::Regime::Range},
        {3, market::Regime::Uptrend}
    };
    const auto result = research::SharedTrendGridPortfolioExecution{}.run(
        bars(), orders, regimes, {{180000, 100.0, 0.001}}, cfg);
    if (!result.valid || result.acceptedEntries != 2 ||
        result.trades.size() != 2 || result.finalEquity <= 0.0) {
        std::cerr << "shared 1m execution must accept both sleeves under one budget: "
                  << result.error << "\n";
        return 1;
    }
    const auto gridIt = std::find_if(result.trades.begin(), result.trades.end(),
        [](const research::SharedPortfolioExecutionTrade& t) {
            return t.sleeve == research::SharedPortfolioSleeve::DynamicGrid;
        });
    const auto trendIt = std::find_if(result.trades.begin(), result.trades.end(),
        [](const research::SharedPortfolioExecutionTrade& t) {
            return t.sleeve == research::SharedPortfolioSleeve::Trend;
        });
    if (gridIt == result.trades.end() || !near(gridIt->quantity, 20.0) ||
        !near(gridIt->funding, -2.0) || !near(result.totalFunding, -4.0) ||
        trendIt == result.trades.end() ||
        trendIt->exitReason != "trend_regime_handoff" ||
        !near(trendIt->initialStopPrice, 97.0) ||
        !near(trendIt->initialRiskUsdt, 60.0) ||
        !near(trendIt->maePrice, 1.0) ||
        !near(trendIt->mfePrice, 3.0) ||
        !near(trendIt->maeR, 1.0 / 3.0) ||
        !near(trendIt->mfeR, 1.0) ||
        !near(trendIt->stopGapLossUsdt, 0.0) ||
        result.regimeUnwinds != 2 || result.ledger.empty()) return 2;

    // A gap through the theoretical stop is measured separately from PnL.
    auto gapBars = bars();
    gapBars.candles[1] = {60000, 119999, 95.0, 96.0, 94.0, 95.0, 1.0};
    const auto gapResult = research::SharedTrendGridPortfolioExecution{}.run(
        gapBars,
        {{31, 0, research::SharedPortfolioSleeve::Trend,
          research::SharedPortfolioSide::Long,
          research::SharedPortfolioOrderKind::MarketAtOpen,
          20.0, 0.0, 97.0, 110.0, false}},
        {{0, market::Regime::Uptrend}, {3, market::Regime::Uptrend}}, {}, cfg);
    auto gapSlipCfg = cfg;
    gapSlipCfg.slippageBps = 10.0;
    const auto gapSlipResult = research::SharedTrendGridPortfolioExecution{}.run(
        gapBars,
        {{32, 0, research::SharedPortfolioSleeve::Trend,
          research::SharedPortfolioSide::Long,
          research::SharedPortfolioOrderKind::MarketAtOpen,
          20.0, 0.0, 97.0, 110.0, false}},
        {{0, market::Regime::Uptrend}, {3, market::Regime::Uptrend}}, {}, gapSlipCfg);
    if (!gapResult.valid || gapResult.trades.size() != 1 ||
        gapResult.trades.front().exitReason != "stop_loss" ||
        !near(gapResult.trades.front().stopGapLossUsdt, 40.0) ||
        !near(gapResult.trades.front().maePrice, 6.0) ||
        !near(gapResult.trades.front().initialRiskUsdt, 60.0) ||
        !gapSlipResult.valid || gapSlipResult.trades.size() != 1 ||
        !near(gapSlipResult.trades.front().stopGapLossUsdt, 40.0) ||
        !near(gapSlipResult.trades.front().exitSlippage, 1.9)) {
        std::cerr << "stop gap, MAE and initial risk diagnostics must be recorded\\n";
        return 9;
    }

    // The standalone trend backtest allows only one live trend position.
    // A second same-regime signal must be rejected rather than pyramided.
    std::vector<research::SharedPortfolioEntryOrder> overlappingTrend{
        {21, 0, research::SharedPortfolioSleeve::Trend,
         research::SharedPortfolioSide::Long,
         research::SharedPortfolioOrderKind::MarketAtOpen, 1.0, 0.0, 97.0, 110.0, false},
        {22, 1, research::SharedPortfolioSleeve::Trend,
         research::SharedPortfolioSide::Long,
         research::SharedPortfolioOrderKind::MarketAtOpen, 1.0, 0.0, 97.0, 110.0, false}
    };
    const auto singleTrend = research::SharedTrendGridPortfolioExecution{}.run(
        bars(), overlappingTrend,
        {{0, market::Regime::Uptrend}, {1, market::Regime::Uptrend}}, {}, cfg);
    if (!singleTrend.valid || singleTrend.acceptedEntries != 1 ||
        singleTrend.rejectedEntries != 1 || singleTrend.trades.size() != 1 ||
        singleTrend.ledger.empty()) return 7;

    // A range-only resting limit is cancelled on the first non-Range regime.
    std::vector<research::SharedPortfolioEntryOrder> pending{
        {9, 0, research::SharedPortfolioSleeve::DynamicGrid,
         research::SharedPortfolioSide::Long,
         research::SharedPortfolioOrderKind::Limit, 1.0, 90.0, 80.0, 110.0, true}
    };
    const auto cancelled = research::SharedTrendGridPortfolioExecution{}.run(
        bars(), pending, {{0, market::Regime::Range}, {1, market::Regime::Uptrend}},
        {}, cfg);
    if (!cancelled.valid || cancelled.cancelledOrders != 1 ||
        cancelled.acceptedEntries != 0) return 3;

    // An invalid candle interval must fail closed.
    auto invalidBars = bars(); invalidBars.interval = "15m";
    const auto invalid = research::SharedTrendGridPortfolioExecution{}.run(
        invalidBars, {}, {}, {}, cfg);
    if (invalid.valid) return 4;

    auto malformedOrder = orders.front();
    malformedOrder.targetPrice = std::nan("");
    const auto badOrder = research::SharedTrendGridPortfolioExecution{}.run(
        bars(), {malformedOrder}, regimes, {}, cfg);
    if (badOrder.valid) return 5;

    const auto intraMinuteFunding = research::SharedTrendGridPortfolioExecution{}.run(
        bars(), {}, {}, {{30000, 100.0, 0.0001}}, cfg);
    if (!intraMinuteFunding.valid) return 6;
    const auto fundingBeforeExecution = research::SharedTrendGridPortfolioExecution{}.run(
        bars(), {}, {}, {{-30000, 100.0, 0.0001}}, cfg);
    if (fundingBeforeExecution.valid) return 8;

    // Sparrow's virtual risk distance sizes the position but does not create
    // a protective stop; its explicit EMA event closes at the next 1m open.
    research::SharedPortfolioEntryOrder sparrowOrder{
        41, 0, research::SharedPortfolioSleeve::Trend,
        research::SharedPortfolioSide::Long,
        research::SharedPortfolioOrderKind::MarketAtOpen,
        10.0, 0.0, 95.0, 0.0, false};
    sparrowOrder.protectiveStopEnabled = false;
    sparrowOrder.closeOnRegimeChange = false;
    const auto sparrowExit = research::SharedTrendGridPortfolioExecution{}.run(
        bars(), {sparrowOrder},
        {{0, market::Regime::Uptrend}, {3, market::Regime::Downtrend}},
        {}, cfg,
        {{2, research::SharedPortfolioSleeve::Trend,
          research::SharedPortfolioSide::Long, "sparrow_ema_exit"}});
    if (!sparrowExit.valid || sparrowExit.trades.size() != 1 ||
        sparrowExit.trades.front().exitBar != 2 ||
        sparrowExit.trades.front().exitReason != "sparrow_ema_exit")
        return 10;

    // A Sparrow position is not forcibly closed by the 15m regime handoff.
    const auto sparrowNoHandoff = research::SharedTrendGridPortfolioExecution{}.run(
        bars(), {sparrowOrder},
        {{0, market::Regime::Uptrend}, {3, market::Regime::Downtrend}}, {}, cfg);
    if (!sparrowNoHandoff.valid || sparrowNoHandoff.trades.size() != 1 ||
        sparrowNoHandoff.trades.front().exitReason != "end_of_data")
        return 11;

    // Official Strategy001 ROI ladder: 5% during the first 20 minutes.
    market::KlineSeries roiBars{"BTCUSDT", "1m", {
        {0, 59999, 100.0, 101.0, 99.0, 100.0, 1.0},
        {60000, 119999, 100.0, 106.0, 99.0, 104.0, 1.0},
        {120000, 179999, 104.0, 105.0, 103.0, 104.0, 1.0}
    }};
    research::SharedPortfolioEntryOrder roiOrder{
        51, 0, research::SharedPortfolioSleeve::Trend,
        research::SharedPortfolioSide::Long,
        research::SharedPortfolioOrderKind::MarketAtOpen,
        10.0, 0.0, 90.0, 0.0, false};
    roiOrder.roiScheduleEnabled = true;
    roiOrder.roi0 = 0.05; roiOrder.roi20 = 0.04;
    roiOrder.roi30 = 0.03; roiOrder.roi60 = 0.01;
    roiOrder.closeOnRegimeChange = false;
    const auto roiResult = research::SharedTrendGridPortfolioExecution{}.run(
        roiBars, {roiOrder}, {{0, market::Regime::Uptrend}}, {}, cfg);
    if (!roiResult.valid || roiResult.trades.size() != 1 ||
        roiResult.trades.front().exitReason != "roi_take_profit" ||
        roiResult.trades.front().exitBar != 1 ||
        !near(roiResult.trades.front().exitPrice, 105.12357178589295))
        return 12;

    market::KlineSeries sameBarRoiBars{"BTCUSDT", "1m", {
        {0, 59999, 100.0, 106.0, 99.0, 105.0, 1.0},
        {60000, 119999, 105.0, 106.0, 104.0, 105.0, 1.0}
    }};
    const auto sameBarRoi = research::SharedTrendGridPortfolioExecution{}.run(
        sameBarRoiBars, {roiOrder}, {{0, market::Regime::Uptrend}}, {}, cfg);
    if (!sameBarRoi.valid || sameBarRoi.trades.size() != 1 ||
        sameBarRoi.trades.front().exitReason != "roi_take_profit" ||
        sameBarRoi.trades.front().exitBar != 0 ||
        !near(sameBarRoi.trades.front().exitPrice, 105.12357178589295))
        return 14;

    // Strategy001 exit signals are profit-only; a losing signal is ignored,
    // while a later profitable signal closes at its next executable 1m open.
    market::KlineSeries profitOnlyBars{"BTCUSDT", "1m", {
        {0, 59999, 100.0, 101.0, 99.0, 100.0, 1.0},
        {60000, 119999, 99.0, 100.0, 98.0, 99.0, 1.0},
        {120000, 179999, 101.0, 102.0, 100.0, 101.0, 1.0},
        {180000, 239999, 101.0, 102.0, 100.0, 101.0, 1.0}
    }};
    auto profitOnlyOrder = roiOrder;
    profitOnlyOrder.orderId = 52;
    profitOnlyOrder.roiScheduleEnabled = false;
    const auto profitOnlyResult =
        research::SharedTrendGridPortfolioExecution{}.run(
            profitOnlyBars, {profitOnlyOrder},
            {{0, market::Regime::Uptrend}}, {}, cfg,
            {{1, research::SharedPortfolioSleeve::Trend,
              research::SharedPortfolioSide::Long, "strategy001_exit_signal", true},
             {2, research::SharedPortfolioSleeve::Trend,
              research::SharedPortfolioSide::Long, "strategy001_exit_signal", true}});
    if (!profitOnlyResult.valid || profitOnlyResult.trades.size() != 1 ||
        profitOnlyResult.trades.front().exitReason != "strategy001_exit_signal" ||
        profitOnlyResult.trades.front().exitBar != 2)
        return 13;

    std::cout << "shared trend-grid execution tests passed\n";
    return 0;
}
