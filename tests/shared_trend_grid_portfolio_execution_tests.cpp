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

    // A settlement at bar-open + 1ms is applied at the next executable
    // 1m open. A position closed at the bar open is therefore not charged.
    const auto closedBeforeFunding = research::SharedTrendGridPortfolioExecution{}.run(
        bars(),
        {{41, 0, research::SharedPortfolioSleeve::Trend,
          research::SharedPortfolioSide::Long,
          research::SharedPortfolioOrderKind::MarketAtOpen,
          20.0, 0.0, 97.0, 110.0, false}},
        {{0, market::Regime::Uptrend}, {1, market::Regime::Downtrend}},
        {{60001, 100.0, 0.001}}, cfg);
    if (!closedBeforeFunding.valid || closedBeforeFunding.trades.size() != 1 ||
        closedBeforeFunding.trades.front().exitReason != "trend_regime_handoff" ||
        !near(closedBeforeFunding.totalFunding, 0.0) ||
        !near(closedBeforeFunding.trades.front().funding, 0.0)) return 10;

    // A position opened at the bar open exists by a settlement one millisecond
    // later and must be charged once when the event is reached at the next 1m open.
    const auto openedBeforeFunding = research::SharedTrendGridPortfolioExecution{}.run(
        bars(),
        {{42, 1, research::SharedPortfolioSleeve::Trend,
          research::SharedPortfolioSide::Long,
          research::SharedPortfolioOrderKind::MarketAtOpen,
          20.0, 0.0, 97.0, 110.0, false}},
        {{0, market::Regime::Uptrend}, {1, market::Regime::Uptrend}},
        {{60001, 100.0, 0.001}}, cfg);
    if (!openedBeforeFunding.valid || openedBeforeFunding.trades.size() != 1 ||
        !near(openedBeforeFunding.totalFunding, -2.0) ||
        !near(openedBeforeFunding.trades.front().funding, -2.0)) return 11;

    // Funding sign matrix: payment = -signedQty * mark * rate.
    const auto runFundingCase = [&](research::SharedPortfolioSide side, double rate) {
        const bool isLong = side == research::SharedPortfolioSide::Long;
        const auto order = research::SharedPortfolioEntryOrder{
            50, 1, research::SharedPortfolioSleeve::Trend, side,
            research::SharedPortfolioOrderKind::MarketAtOpen,
            20.0, 0.0, isLong ? 97.0 : 103.0,
            isLong ? 110.0 : 90.0, false};
        const auto regime = isLong ? market::Regime::Uptrend : market::Regime::Downtrend;
        return research::SharedTrendGridPortfolioExecution{}.run(
            bars(), {order}, {{0, regime}, {1, regime}},
            {{60001, 100.0, rate}}, cfg);
    };
    const auto longPositive = runFundingCase(research::SharedPortfolioSide::Long, 0.001);
    const auto shortPositive = runFundingCase(research::SharedPortfolioSide::Short, 0.001);
    const auto longNegative = runFundingCase(research::SharedPortfolioSide::Long, -0.001);
    const auto shortNegative = runFundingCase(research::SharedPortfolioSide::Short, -0.001);
    if (!longPositive.valid || !shortPositive.valid ||
        !longNegative.valid || !shortNegative.valid ||
        !near(longPositive.totalFunding, -2.0) ||
        !near(shortPositive.totalFunding, 2.0) ||
        !near(longNegative.totalFunding, 2.0) ||
        !near(shortNegative.totalFunding, -2.0)) return 12;

    // Multiple ordered settlements must each be charged exactly once.
    const auto multipleFunding = research::SharedTrendGridPortfolioExecution{}.run(
        bars(),
        {{60, 1, research::SharedPortfolioSleeve::Trend,
          research::SharedPortfolioSide::Long,
          research::SharedPortfolioOrderKind::MarketAtOpen,
          20.0, 0.0, 97.0, 110.0, false}},
        {{0, market::Regime::Uptrend}, {1, market::Regime::Uptrend}},
        {{60001, 100.0, 0.001}, {120001, 100.0, -0.002}}, cfg);
    if (!multipleFunding.valid || multipleFunding.trades.size() != 1 ||
        !near(multipleFunding.totalFunding, 2.0) ||
        !near(multipleFunding.trades.front().funding, 2.0)) return 13;

    const auto duplicateFunding = research::SharedTrendGridPortfolioExecution{}.run(
        bars(), {}, {}, {{60001, 100.0, 0.001}, {60001, 100.0, 0.001}}, cfg);
    const auto unorderedFunding = research::SharedTrendGridPortfolioExecution{}.run(
        bars(), {}, {}, {{120001, 100.0, 0.001}, {60001, 100.0, 0.001}}, cfg);
    if (duplicateFunding.valid || unorderedFunding.valid) return 14;

    const auto intraMinuteFunding = research::SharedTrendGridPortfolioExecution{}.run(
        bars(), {}, {}, {{30000, 100.0, 0.0001}}, cfg);
    if (!intraMinuteFunding.valid) return 6;
    const auto fundingBeforeExecution = research::SharedTrendGridPortfolioExecution{}.run(
        bars(), {}, {}, {{-30000, 100.0, 0.0001}}, cfg);
    if (fundingBeforeExecution.valid) return 8;

    std::cout << "shared trend-grid execution tests passed\n";
    return 0;
}
