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
    orders[0].signalFeatures = {
        100.0, 2.0, 99.0, 101.0, 100.0, 103.0, 102.0,
        105.0, 95.0, 96.0, 104.0, 0.5, 1.5, 3.0, true, true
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
        !near(trendIt->signalFeatures.signalClose, 100.0) ||
        !near(trendIt->signalFeatures.strategyAtr, 2.0) ||
        !near(trendIt->signalFeatures.h1FastEma, 101.0) ||
        !near(trendIt->signalFeatures.h4SlowEma, 102.0) ||
        !near(trendIt->signalFeatures.breakoutDistanceAtr, 0.5) ||
        !near(trendIt->signalFeatures.stopDistanceAtr, 1.5) ||
        !trendIt->signalFeatures.pullbackDetected ||
        !trendIt->signalFeatures.breakoutConfirmed ||
        result.regimeUnwinds != 2 || result.ledger.empty()) return 2;

    // G14-style exit policy: ignore a regime handoff and rebuild the
    // trend target at exactly 2R from the actual fill and initial stop.
    auto rrBars = bars();
    rrBars.candles[1].high = 105.0;
    rrBars.candles[2].high = 106.0;
    auto rr2Cfg = cfg;
    rr2Cfg.trendTargetRiskReward = 2.0;
    rr2Cfg.holdTrendUntilBarrier = true;
    const auto rr2Held = research::SharedTrendGridPortfolioExecution{}.run(
        rrBars,
        {{41, 0, research::SharedPortfolioSleeve::Trend,
          research::SharedPortfolioSide::Long,
          research::SharedPortfolioOrderKind::MarketAtOpen,
          1.0, 0.0, 97.0, 110.0, false}},
        {{0, market::Regime::Uptrend}, {1, market::Regime::Downtrend}}, {}, rr2Cfg);
    if (!rr2Held.valid || rr2Held.trades.size() != 1 ||
        rr2Held.trades.front().exitReason != "take_profit" ||
        !near(rr2Held.trades.front().entryPrice, 100.0) ||
        !near(rr2Held.trades.front().exitPrice, 106.0) ||
        rr2Held.trades.front().exitBar != 2 ||
        rr2Held.regimeUnwinds != 0) {
        std::cerr << "RR2 trend position must survive regime handoff and exit at 2R\\n";
        return 10;
    }

    auto shortRrBars = bars();
    shortRrBars.candles[1] = {60000, 119999, 100.0, 101.0, 95.0, 99.0, 1.0};
    shortRrBars.candles[2] = {120000, 179999, 99.0, 100.0, 94.0, 98.0, 1.0};
    const auto shortRr2Held = research::SharedTrendGridPortfolioExecution{}.run(
        shortRrBars,
        {{42, 0, research::SharedPortfolioSleeve::Trend,
          research::SharedPortfolioSide::Short,
          research::SharedPortfolioOrderKind::MarketAtOpen,
          1.0, 0.0, 103.0, 90.0, false}},
        {{0, market::Regime::Downtrend}, {1, market::Regime::Uptrend}}, {}, rr2Cfg);
    if (!shortRr2Held.valid || shortRr2Held.trades.size() != 1 ||
        shortRr2Held.trades.front().exitReason != "take_profit" ||
        !near(shortRr2Held.trades.front().entryPrice, 100.0) ||
        !near(shortRr2Held.trades.front().exitPrice, 94.0) ||
        shortRr2Held.trades.front().exitBar != 2 ||
        shortRr2Held.regimeUnwinds != 0) {
        std::cerr << "short RR2 position must survive regime handoff and exit at 2R\\n";
        return 11;
    }

    // G15-style gate: retain the original 2.5R target, but defer a regime
    // handoff until the position can exit at or above 2R.
    auto gatedLongBars = bars();
    gatedLongBars.candles[1] = {60000, 119999, 100.0, 104.0, 99.0, 103.0, 1.0};
    gatedLongBars.candles[2] = {120000, 179999, 103.0, 105.5, 102.0, 104.0, 1.0};
    gatedLongBars.candles[3] = {180000, 239999, 104.0, 106.0, 103.0, 105.0, 1.0};
    auto gatedCfg = cfg;
    gatedCfg.trendRegimeExitMinR = 2.0;
    const auto gatedLong = research::SharedTrendGridPortfolioExecution{}.run(
        gatedLongBars,
        {{51, 0, research::SharedPortfolioSleeve::Trend,
          research::SharedPortfolioSide::Long,
          research::SharedPortfolioOrderKind::MarketAtOpen,
          1.0, 0.0, 97.0, 107.5, false}},
        {{0, market::Regime::Uptrend}, {1, market::Regime::Downtrend}}, {}, gatedCfg);
    if (!gatedLong.valid || gatedLong.trades.size() != 1 ||
        gatedLong.trades.front().exitReason != "trend_regime_handoff_after_rr_threshold" ||
        !near(gatedLong.trades.front().exitPrice, 106.0) ||
        gatedLong.trades.front().exitBar != 3) {
        std::cerr << "long regime handoff must wait until 2R is reached\\n";
        return 12;
    }

    auto gatedShortBars = bars();
    gatedShortBars.candles[1] = {60000, 119999, 100.0, 101.0, 95.0, 97.0, 1.0};
    gatedShortBars.candles[2] = {120000, 179999, 97.0, 98.0, 94.5, 96.0, 1.0};
    gatedShortBars.candles[3] = {180000, 239999, 96.0, 97.0, 94.0, 95.0, 1.0};
    const auto gatedShort = research::SharedTrendGridPortfolioExecution{}.run(
        gatedShortBars,
        {{52, 0, research::SharedPortfolioSleeve::Trend,
          research::SharedPortfolioSide::Short,
          research::SharedPortfolioOrderKind::MarketAtOpen,
          1.0, 0.0, 103.0, 92.5, false}},
        {{0, market::Regime::Downtrend}, {1, market::Regime::Uptrend}}, {}, gatedCfg);
    if (!gatedShort.valid || gatedShort.trades.size() != 1 ||
        gatedShort.trades.front().exitReason != "trend_regime_handoff_after_rr_threshold" ||
        !near(gatedShort.trades.front().exitPrice, 94.0) ||
        gatedShort.trades.front().exitBar != 3) {
        std::cerr << "short regime handoff must wait until 2R is reached\\n";
        return 13;
    }

    auto shortImmediateCfg = gatedCfg;
    shortImmediateCfg.trendRegimeExitMinRShort = 0.0;
    const auto shortImmediate = research::SharedTrendGridPortfolioExecution{}.run(
        shortRrBars,
        {{54, 0, research::SharedPortfolioSleeve::Trend,
          research::SharedPortfolioSide::Short,
          research::SharedPortfolioOrderKind::MarketAtOpen,
          1.0, 0.0, 103.0, 92.5, false}},
        {{0, market::Regime::Downtrend}, {1, market::Regime::Uptrend}},
        {}, shortImmediateCfg);
    if (!shortImmediate.valid || shortImmediate.trades.size() != 1 ||
        shortImmediate.trades.front().exitReason != "trend_regime_handoff" ||
        !near(shortImmediate.trades.front().exitPrice, 100.0) ||
        shortImmediate.trades.front().exitBar != 1) {
        std::cerr << "short-side zero threshold must preserve immediate regime exit\\n";
        return 15;
    }

    auto recoveredBars = bars();
    recoveredBars.candles[1] = {60000, 119999, 100.0, 105.0, 99.0, 104.0, 1.0};
    recoveredBars.candles[2] = {120000, 179999, 104.0, 105.5, 103.0, 104.0, 1.0};
    recoveredBars.candles[3] = {180000, 239999, 104.0, 110.0, 103.0, 109.0, 1.0};
    const auto recoveredRegime = research::SharedTrendGridPortfolioExecution{}.run(
        recoveredBars,
        {{53, 0, research::SharedPortfolioSleeve::Trend,
          research::SharedPortfolioSide::Long,
          research::SharedPortfolioOrderKind::MarketAtOpen,
          1.0, 0.0, 97.0, 107.5, false}},
        {{0, market::Regime::Uptrend}, {1, market::Regime::Downtrend},
         {2, market::Regime::Uptrend}}, {}, gatedCfg);
    if (!recoveredRegime.valid || recoveredRegime.trades.size() != 1 ||
        recoveredRegime.trades.front().exitReason != "take_profit" ||
        !near(recoveredRegime.trades.front().exitPrice, 107.5) ||
        recoveredRegime.trades.front().exitBar != 3) {
        std::cerr << "recovered entry regime must cancel the pending handoff exit\\n";
        return 14;
    }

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

    std::cout << "shared trend-grid execution tests passed\n";
    return 0;
}
