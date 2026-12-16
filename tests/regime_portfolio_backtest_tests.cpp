#include "research/RegimePortfolioBacktest.h"

#include <cmath>
#include <iostream>
#include <vector>

namespace {
market::KlineSeries makeBars(const std::vector<market::Candle>& candles) {
    return {"BTCUSDT", "15m", candles};
}
bool near(double a, double b, double tolerance = 1e-7) {
    return std::abs(a - b) <= tolerance;
}
}

int main() {
    const auto bars = makeBars({
        {0, 899999, 100.0, 101.0, 99.0, 100.0, 10.0},
        {900000, 1799999, 100.0, 103.0, 98.0, 102.0, 10.0},
        {1800000, 2699999, 101.0, 111.0, 100.0, 110.0, 10.0},
        {2700000, 3599999, 110.0, 111.0, 109.0, 110.0, 10.0}
    });
    std::vector<market::Regime> regimes(4, market::Regime::Uptrend);
    std::vector<research::BacktestSignal> up(4), down(4), range(4);
    up[0] = {research::TradeSide::Long, 95.0, 110.0, true};
    const std::vector<research::FundingEvent> funding{{1200000, 100.0, 0.001}};
    research::RegimeBacktestConfig config;
    config.initialEquity = 10000.0;
    config.riskFraction = 0.01;
    config.maxLeverage = 1.0;
    config.takerFeeRate = 0.0005;
    config.slippageBps = 2.0;

    const auto result = research::RegimePortfolioBacktest{}.run(
        bars, regimes, up, down, range, funding, config);
    if (!result.valid || result.trades != 1 || result.targetExits != 1 ||
        result.stopExits != 0 || result.ledger.size() != 1) {
        std::cerr << "basic regime portfolio backtest failed\n";
        return 1;
    }
    const auto& trade = result.ledger.front();
    if (trade.side != research::TradeSide::Long ||
        trade.regime != market::Regime::Uptrend ||
        trade.entryBar != 1 || trade.exitBar != 2 ||
        !(trade.quantity > 19.4 && trade.quantity < 19.5) || trade.funding >= 0.0 ||
        trade.fees <= 0.0 || trade.netPnl <= 0.0) {
        std::cerr << "trade ledger/cost accounting failed: side="
                  << static_cast<int>(trade.side) << " regime="
                  << static_cast<int>(trade.regime) << " entryBar=" << trade.entryBar
                  << " exitBar=" << trade.exitBar << " qty=" << trade.quantity
                  << " funding=" << trade.funding << " fees=" << trade.fees
                  << " netPnl=" << trade.netPnl << "\\n";
        return 2;
    }
    if (!near(result.totalFunding, trade.funding) ||
        !near(result.finalEquity,
              config.initialEquity + trade.grossPnl - trade.fees + trade.funding, 1e-6) ||
        !near(result.totalReturn, result.finalEquity / config.initialEquity - 1.0)) {
        std::cerr << "equity reconciliation failed\n";
        return 3;
    }

    auto halfRiskSignals = up;
    halfRiskSignals[0].riskMultiplier = 0.5;
    const auto halfRisk = research::RegimePortfolioBacktest{}.run(
        bars, regimes, halfRiskSignals, down, range, funding, config);
    if (!halfRisk.valid || halfRisk.trades != 1 ||
        !near(halfRisk.ledger.front().quantity, trade.quantity * 0.5, 1e-7)) {
        std::cerr << "matrix risk multiplier must scale backtest position size\n";
        return 9;
    }

    // Intrabar ambiguity is resolved conservatively: stop takes precedence.
    // This avoids optimistic fills when OHLC data cannot reveal tick order.
    auto ambiguousBars = makeBars({
        {0, 899999, 100.0, 101.0, 99.0, 100.0, 10.0},
        {900000, 1799999, 100.0, 103.0, 98.0, 102.0, 10.0},
        {1800000, 2699999, 100.0, 111.0, 94.0, 105.0, 10.0},
        {2700000, 3599999, 105.0, 106.0, 104.0, 105.0, 10.0}
    });
    const auto conservative = research::RegimePortfolioBacktest{}.run(
        ambiguousBars, regimes, up, down, range, {}, config);
    if (!conservative.valid || conservative.trades != 1 ||
        conservative.stopExits != 1 || conservative.targetExits != 0 ||
        conservative.ledger.front().netPnl >= 0.0) {
        std::cerr << "conservative intrabar stop precedence failed\n";
        return 4;
    }

    auto badFunding = funding;
    badFunding.push_back({1100000, 100.0, 0.001});
    const auto rejected = research::RegimePortfolioBacktest{}.run(
        bars, regimes, up, down, range, badFunding, config);
    if (rejected.valid) {
        std::cerr << "unordered funding events should be rejected\n";
        return 5;
    }

    // Regime changes are acted on at the NEXT candle open, not
    // retroactively at the prior candle open/close. The old position is
    // drained before the new regime can open a position.
    auto transitionBars = makeBars({
        {0, 899999, 100.0, 101.0, 99.0, 100.0, 10.0},
        {900000, 1799999, 100.0, 103.0, 98.0, 102.0, 10.0},
        {1800000, 2699999, 100.0, 105.0, 99.0, 102.0, 10.0},
        {2700000, 3599999, 102.0, 104.0, 101.0, 103.0, 10.0}
    });
    auto transitionRegimes = regimes;
    transitionRegimes[1] = market::Regime::Downtrend;
    transitionRegimes[2] = market::Regime::Downtrend;
    transitionRegimes[3] = market::Regime::Downtrend;
    const auto transitionExit = research::RegimePortfolioBacktest{}.run(
        transitionBars, transitionRegimes, up, down, range, {}, config);
    if (!transitionExit.valid || transitionExit.trades != 1 ||
        transitionExit.ledger.front().exitBar != 2 ||
        transitionExit.ledger.front().regime != market::Regime::Uptrend ||
        transitionExit.targetExits != 0 || transitionExit.stopExits != 0) {
        std::cerr << "regime transition should drain old position at next bar open\\n";
        return 7;
    }

    // Research delay: valid-to-valid regime changes retain the old position
    // for exactly N full 15m bars, then exit at the next bar open.
    auto delayedConfig = config;
    delayedConfig.transitionExitDelayBars = 1;
    const auto delayedTransition = research::RegimePortfolioBacktest{}.run(
        transitionBars, transitionRegimes, up, down, range, {}, delayedConfig);
    if (!delayedTransition.valid || delayedTransition.trades != 1 ||
        delayedTransition.ledger.front().exitBar != 3 ||
        delayedTransition.ledger.front().exitReason != "regime_transition") {
        std::cerr << "one-bar delayed transition exit failed\\n";
        return 10;
    }

    // Targeted experiment: only Downtrend -> Range may receive a delay.
    // Build a short position, confirm Range at bar 2, then exit one bar later.
    auto targetedBars = makeBars({
        {0, 899999, 100.0, 101.0, 99.0, 100.0, 10.0},
        {900000, 1799999, 100.0, 102.0, 99.0, 101.0, 10.0},
        {1800000, 2699999, 101.0, 103.0, 100.0, 102.0, 10.0},
        {2700000, 3599999, 102.0, 104.0, 101.0, 103.0, 10.0},
        {3600000, 4499999, 103.0, 104.0, 102.0, 103.0, 10.0}
    });
    std::vector<market::Regime> targetedRegimes(5, market::Regime::Downtrend);
    targetedRegimes[2] = market::Regime::Range;
    targetedRegimes[3] = market::Regime::Range;
    targetedRegimes[4] = market::Regime::Range;
    std::vector<research::BacktestSignal> targetedDown(5), targetedUp(5), targetedRange(5);
    targetedDown[0] = {research::TradeSide::Short, 110.0, 90.0, true};
    auto targetedConfig = config;
    targetedConfig.downtrendToRangeExitDelayBars = 1;
    const auto targetedExit = research::RegimePortfolioBacktest{}.run(
        targetedBars, targetedRegimes, targetedUp, targetedDown, targetedRange, {}, targetedConfig);
    if (!targetedExit.valid || targetedExit.trades != 1 ||
        targetedExit.ledger.front().exitBar != 4 ||
        targetedExit.ledger.front().exitReason != "regime_transition") {
        std::cerr << "targeted downtrend-to-range one-bar delay failed\\n";
        return 12;
    }

    // Conditional gate uses only the closed-H1 snapshot attached to the
    // regime decision. Low directional efficiency exits immediately.
    auto gatedConfig = targetedConfig;
    gatedConfig.downtrendToRangeDelayMinEfficiency = 0.25;
    std::vector<research::TradeDecisionSnapshot> lowEfficiencySnapshots(5);
    for (auto& snapshot : lowEfficiencySnapshots) snapshot.available = true;
    lowEfficiencySnapshots[2].rangeEfficiency = 0.10;
    const auto lowEfficiencyExit = research::RegimePortfolioBacktest{}.run(
        targetedBars, targetedRegimes, targetedUp, targetedDown, targetedRange,
        {}, gatedConfig, {}, lowEfficiencySnapshots);
    if (!lowEfficiencyExit.valid || lowEfficiencyExit.trades != 1 ||
        lowEfficiencyExit.ledger.front().exitBar != 3) {
        std::cerr << "efficiency gate must exit immediately below threshold\\n";
        return 14;
    }
    auto highEfficiencySnapshots = lowEfficiencySnapshots;
    highEfficiencySnapshots[2].rangeEfficiency = 0.30;
    const auto highEfficiencyExit = research::RegimePortfolioBacktest{}.run(
        targetedBars, targetedRegimes, targetedUp, targetedDown, targetedRange,
        {}, gatedConfig, {}, highEfficiencySnapshots);
    if (!highEfficiencyExit.valid || highEfficiencyExit.trades != 1 ||
        highEfficiencyExit.ledger.front().exitBar != 4) {
        std::cerr << "efficiency gate must delay above threshold\\n";
        return 15;
    }

    // The targeted rule must not delay a Downtrend -> Uptrend reversal.
    auto reversalRegimes = targetedRegimes;
    reversalRegimes[2] = market::Regime::Uptrend;
    reversalRegimes[3] = market::Regime::Uptrend;
    reversalRegimes[4] = market::Regime::Uptrend;
    const auto reversalImmediate = research::RegimePortfolioBacktest{}.run(
        targetedBars, reversalRegimes, targetedUp, targetedDown, targetedRange, {}, targetedConfig);
    if (!reversalImmediate.valid || reversalImmediate.trades != 1 ||
        reversalImmediate.ledger.front().exitBar != 3) {
        std::cerr << "targeted delay must not affect opposite-trend reversal\\n";
        return 13;
    }

    // Unknown regime is fail-closed and drains an existing position at the
    // next open, with no new entry permitted in the unknown state.
    auto unknownRegimes = regimes;
    unknownRegimes[1] = market::Regime::Unknown;
    unknownRegimes[2] = market::Regime::Unknown;
    unknownRegimes[3] = market::Regime::Unknown;
    const auto unknownExit = research::RegimePortfolioBacktest{}.run(
        transitionBars, unknownRegimes, up, down, range, {}, config);
    if (!unknownExit.valid || unknownExit.trades != 1 ||
        unknownExit.ledger.front().exitBar != 2) {
        std::cerr << "unknown regime must drain position at next bar open\\n";
        return 8;
    }

    // Delay must never weaken the Unknown fail-closed rule.
    auto delayedUnknownConfig = config;
    delayedUnknownConfig.transitionExitDelayBars = 8;
    const auto delayedUnknownExit = research::RegimePortfolioBacktest{}.run(
        transitionBars, unknownRegimes, up, down, range, {}, delayedUnknownConfig);
    if (!delayedUnknownExit.valid || delayedUnknownExit.trades != 1 ||
        delayedUnknownExit.ledger.front().exitBar != 2) {
        std::cerr << "unknown regime must bypass transition delay\\n";
        return 11;
    }

    // The signal on the final candle has no next candle and must not be filled.
    std::vector<research::BacktestSignal> lastSignal(4);
    lastSignal[3] = {research::TradeSide::Long, 95.0, 110.0, true};
    const auto noLookahead = research::RegimePortfolioBacktest{}.run(
        bars, regimes, lastSignal, down, range, {}, config);
    if (!noLookahead.valid || noLookahead.trades != 0) {
        std::cerr << "last-bar look-ahead prevention failed\n";
        return 6;
    }

    std::cout << "regime portfolio backtest tests passed\n";
    return 0;
}
