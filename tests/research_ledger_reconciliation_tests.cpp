#include "research/RegimePortfolioBacktest.h"
#include "research/ResearchExecutionAdapter.h"

#include <cmath>
#include <iostream>
#include <vector>

namespace {
bool closeTo(double a, double b, double eps = 1e-7) {
    return std::abs(a - b) <= eps;
}
}

int main() {
    // One deterministic long trade with one funding event. The backtest and
    // the account ledger must produce the same final wallet/equity.
    market::KlineSeries bars;
    bars.symbol = "BTCUSDT";
    bars.interval = "15m";
    bars.candles = {
        {0,       899999, 60000.0, 60050.0, 59950.0, 60000.0, 10.0},
        {900000, 1799999, 60000.0, 60600.0, 59950.0, 60500.0, 12.0},
        {1800000,2699999, 60500.0, 61100.0, 60400.0, 61000.0, 15.0}
    };

    std::vector<market::Regime> regimes(3, market::Regime::Unknown);
    regimes[0] = market::Regime::Uptrend;
    std::vector<research::BacktestSignal> longSignals(3);
    std::vector<research::BacktestSignal> noSignals(3);
    longSignals[0] = {research::TradeSide::Long, 59000.0, 62000.0, true};

    const research::FundingEvent backtestFunding{2000000, 60500.0, 0.0001};
    research::RegimePortfolioBacktest runner;
    const auto result = runner.run(
        bars, regimes, longSignals, noSignals, noSignals,
        std::vector<research::FundingEvent>{backtestFunding});
    if (!result.valid || result.trades != 1) {
        std::cerr << "backtest did not produce the expected single trade\n";
        return 1;
    }

    const auto& trade = result.ledger.front();
    research::ResearchAccountLedger ledger(result.initialEquity);
    research::ResearchExecutionAdapter adapter(ledger);
    if (!adapter.valid()) return 2;

    constexpr double slip = 2.0 / 10000.0;
    const bool isLong = trade.side == research::TradeSide::Long;
    const double rawEntry = isLong
        ? trade.entryPrice / (1.0 + slip)
        : trade.entryPrice / (1.0 - slip);
    const double rawExit = isLong
        ? trade.exitPrice / (1.0 - slip)
        : trade.exitPrice / (1.0 + slip);

    if (adapter.markToMarket(rawEntry, bars.candles[trade.entryBar].openTimeMs) !=
        research::ResearchEventResult::Applied) return 3;

    research::ResearchExecutionRequest entry;
    entry.requestId = "reconcile-entry";
    entry.symbol = bars.symbol;
    entry.signedQuantity = isLong ? trade.quantity : -trade.quantity;
    entry.expectedPrice = rawEntry;
    entry.stopPrice = longSignals[0].stopPrice;
    entry.timestampMs = bars.candles[trade.entryBar].openTimeMs;
    const auto entryResult = adapter.execute(entry);
    if (entryResult.status != research::ResearchExecutionStatus::Filled ||
        !closeTo(entryResult.fill.price, trade.entryPrice) ||
        !closeTo(entryResult.fill.feeAmount,
                 trade.quantity * trade.entryPrice * 0.0005) ||
        !closeTo(entryResult.snapshot.signedPositionQty,
                 isLong ? trade.quantity : -trade.quantity)) return 4;

    const double expectedWalletAfterEntry =
        result.initialEquity - trade.quantity * trade.entryPrice * 0.0005;
    if (!closeTo(entryResult.snapshot.walletBalance, expectedWalletAfterEntry))
        return 5;

    if (adapter.markToMarket(backtestFunding.markPrice,
                             backtestFunding.timestampMs) !=
        research::ResearchEventResult::Applied) return 6;
    const research::LedgerFundingEvent ledgerFunding{
        "reconcile-funding", backtestFunding.timestampMs, backtestFunding.fundingRate};
    if (adapter.applyFunding(ledgerFunding) !=
        research::ResearchEventResult::Applied) return 7;
    if (!closeTo(adapter.snapshot().cumulativeFunding, trade.funding))
        return 8;

    const auto exitTimestamp = bars.candles[trade.exitBar].closeTimeMs;
    if (adapter.markToMarket(rawExit, exitTimestamp) !=
        research::ResearchEventResult::Applied) return 9;

    research::ResearchExecutionRequest exit;
    exit.requestId = "reconcile-exit";
    exit.symbol = bars.symbol;
    exit.signedQuantity = isLong ? -trade.quantity : trade.quantity;
    exit.expectedPrice = rawExit;
    exit.stopPrice = longSignals[0].stopPrice;
    exit.timestampMs = exitTimestamp;
    exit.reduceOnly = true;
    const auto exitResult = adapter.execute(exit);
    if (exitResult.status != research::ResearchExecutionStatus::Filled ||
        !closeTo(exitResult.fill.price, trade.exitPrice) ||
        !closeTo(exitResult.fill.feeAmount,
                 trade.quantity * trade.exitPrice * 0.0005)) return 10;

    const auto& snapshot = adapter.snapshot();
    if (!closeTo(snapshot.signedPositionQty, 0.0) ||
        !closeTo(snapshot.walletBalance, result.finalEquity) ||
        !closeTo(snapshot.equity, result.finalEquity) ||
        !closeTo(snapshot.realizedTradingPnL, trade.grossPnl) ||
        !closeTo(snapshot.totalTradingFees, trade.fees) ||
        !closeTo(snapshot.cumulativeFunding, trade.funding) ||
        !closeTo(trade.netPnl, result.finalEquity - result.initialEquity)) {
        std::cerr << "adapter/backtest reconciliation mismatch: "
                  << "backtest=" << result.finalEquity
                  << " ledger=" << snapshot.equity << '\n';
        return 11;
    }

    // Deterministic short trade: reconcile the legacy backtest against the
    // adapter and ledger, including a positive funding payment to the short.
    auto shortBars = bars;
    std::vector<market::Regime> shortRegimes(3, market::Regime::Unknown);
    shortRegimes[0] = market::Regime::Downtrend;
    std::vector<research::BacktestSignal> shortSignals(3);
    shortSignals[0] = {research::TradeSide::Short, 62000.0, 58000.0, true};
    const auto shortBacktest = runner.run(
        shortBars, shortRegimes, noSignals, shortSignals, noSignals,
        std::vector<research::FundingEvent>{backtestFunding});
    if (!shortBacktest.valid || shortBacktest.trades != 1 ||
        shortBacktest.ledger.front().side != research::TradeSide::Short) return 20;

    const auto& shortTrade = shortBacktest.ledger.front();
    research::ResearchAccountLedger shortParityLedger(shortBacktest.initialEquity);
    research::ResearchExecutionAdapter shortAdapter(shortParityLedger);
    if (!shortAdapter.valid()) return 21;

    const double shortRawEntry = shortTrade.entryPrice / (1.0 - slip);
    const double shortRawExit = shortTrade.exitPrice / (1.0 + slip);
    const auto shortEntryTimestamp = shortBars.candles[shortTrade.entryBar].openTimeMs;
    if (shortAdapter.markToMarket(shortRawEntry, shortEntryTimestamp) !=
        research::ResearchEventResult::Applied) return 22;

    research::ResearchExecutionRequest shortEntryRequest;
    shortEntryRequest.requestId = "short-reconcile-entry";
    shortEntryRequest.symbol = shortBars.symbol;
    shortEntryRequest.signedQuantity = -shortTrade.quantity;
    shortEntryRequest.expectedPrice = shortRawEntry;
    shortEntryRequest.stopPrice = shortSignals[0].stopPrice;
    shortEntryRequest.timestampMs = shortEntryTimestamp;
    const auto shortEntryResult = shortAdapter.execute(shortEntryRequest);
    if (shortEntryResult.status != research::ResearchExecutionStatus::Filled ||
        !closeTo(shortEntryResult.fill.price, shortTrade.entryPrice) ||
        !closeTo(shortEntryResult.fill.feeAmount,
                 shortTrade.quantity * shortTrade.entryPrice * 0.0005) ||
        !closeTo(shortEntryResult.snapshot.signedPositionQty, -shortTrade.quantity))
        return 23;

    const double expectedShortWalletAfterEntry =
        shortBacktest.initialEquity -
        shortTrade.quantity * shortTrade.entryPrice * 0.0005;
    if (!closeTo(shortEntryResult.snapshot.walletBalance,
                 expectedShortWalletAfterEntry)) return 24;

    if (shortAdapter.markToMarket(backtestFunding.markPrice,
                                  backtestFunding.timestampMs) !=
        research::ResearchEventResult::Applied) return 25;
    const research::LedgerFundingEvent shortParityFunding{
        "short-reconcile-funding", backtestFunding.timestampMs,
        backtestFunding.fundingRate};
    if (shortAdapter.applyFunding(shortParityFunding) !=
        research::ResearchEventResult::Applied) return 26;
    if (!closeTo(shortAdapter.snapshot().cumulativeFunding, shortTrade.funding) ||
        shortTrade.funding <= 0.0) return 27;

    const auto shortExitTimestamp =
        shortBars.candles[shortTrade.exitBar].closeTimeMs;
    if (shortAdapter.markToMarket(shortRawExit, shortExitTimestamp) !=
        research::ResearchEventResult::Applied) return 28;

    research::ResearchExecutionRequest shortExitRequest;
    shortExitRequest.requestId = "short-reconcile-exit";
    shortExitRequest.symbol = shortBars.symbol;
    shortExitRequest.signedQuantity = shortTrade.quantity;
    shortExitRequest.expectedPrice = shortRawExit;
    shortExitRequest.stopPrice = shortSignals[0].stopPrice;
    shortExitRequest.timestampMs = shortExitTimestamp;
    shortExitRequest.reduceOnly = true;
    const auto shortExitResult = shortAdapter.execute(shortExitRequest);
    if (shortExitResult.status != research::ResearchExecutionStatus::Filled ||
        !closeTo(shortExitResult.fill.price, shortTrade.exitPrice) ||
        !closeTo(shortExitResult.fill.feeAmount,
                 shortTrade.quantity * shortTrade.exitPrice * 0.0005)) return 29;

    const auto& shortParitySnapshot = shortAdapter.snapshot();
    if (!closeTo(shortParitySnapshot.signedPositionQty, 0.0) ||
        !closeTo(shortParitySnapshot.walletBalance, shortBacktest.finalEquity) ||
        !closeTo(shortParitySnapshot.equity, shortBacktest.finalEquity) ||
        !closeTo(shortParitySnapshot.realizedTradingPnL, shortTrade.grossPnl) ||
        !closeTo(shortParitySnapshot.totalTradingFees, shortTrade.fees) ||
        !closeTo(shortParitySnapshot.cumulativeFunding, shortTrade.funding) ||
        !closeTo(shortTrade.netPnl,
                 shortBacktest.finalEquity - shortBacktest.initialEquity)) {
        std::cerr << "short adapter/backtest reconciliation mismatch: backtest="
                  << shortBacktest.finalEquity
                  << " ledger=" << shortParitySnapshot.equity << '\n';
        return 30;
    }


    // Barrier parity matrix: ordinary stop, target, and gap-through-stop.
    // Each fixture compares the legacy OHLC exit decision with an adapter fill.
    const auto verifyBarrierParity = [&](const char* id, double stop, double target,
                                         double barOpen, double barHigh, double barLow,
                                         bool expectStop, bool expectGap) -> bool {
        auto scenarioBars = bars;
        scenarioBars.candles[2].open = barOpen;
        scenarioBars.candles[2].high = barHigh;
        scenarioBars.candles[2].low = barLow;
        scenarioBars.candles[2].close = barOpen;
        std::vector<research::BacktestSignal> scenarioSignals(3);
        scenarioSignals[0] = {research::TradeSide::Long, stop, target, true};
        const auto scenario = runner.run(
            scenarioBars, regimes, scenarioSignals, noSignals, noSignals, {});
        if (!scenario.valid || scenario.trades != 1 ||
            (expectStop && scenario.stopExits != 1) ||
            (!expectStop && scenario.targetExits != 1)) return false;

        const auto& t = scenario.ledger.front();
        if (t.exitBar != 2) return false;
        const double rawEntryPrice = scenarioBars.candles[1].open;
        const double rawExitPrice = t.exitPrice / (1.0 - slip);
        research::ResearchAccountLedger scenarioLedger(scenario.initialEquity);
        research::ResearchExecutionAdapter scenarioAdapter(scenarioLedger);
        if (!scenarioAdapter.valid()) return false;
        if (scenarioAdapter.markToMarket(rawEntryPrice,
                scenarioBars.candles[1].openTimeMs) !=
            research::ResearchEventResult::Applied) return false;

        research::ResearchExecutionRequest openRequest;
        openRequest.requestId = std::string(id) + "-entry";
        openRequest.symbol = scenarioBars.symbol;
        openRequest.signedQuantity = t.quantity;
        openRequest.expectedPrice = rawEntryPrice;
        openRequest.stopPrice = stop;
        openRequest.timestampMs = scenarioBars.candles[1].openTimeMs;
        const auto opened = scenarioAdapter.execute(openRequest);
        if (opened.status != research::ResearchExecutionStatus::Filled ||
            !closeTo(opened.fill.price, t.entryPrice) ||
            !closeTo(opened.snapshot.signedPositionQty, t.quantity)) return false;

        const auto exitTime = scenarioBars.candles[2].closeTimeMs;
        if (scenarioAdapter.markToMarket(rawExitPrice, exitTime) !=
            research::ResearchEventResult::Applied) return false;
        research::ResearchExecutionRequest closeRequest;
        closeRequest.requestId = std::string(id) + "-exit";
        closeRequest.symbol = scenarioBars.symbol;
        closeRequest.signedQuantity = -t.quantity;
        closeRequest.expectedPrice = rawExitPrice;
        closeRequest.stopPrice = stop;
        closeRequest.timestampMs = exitTime;
        closeRequest.reduceOnly = true;
        const auto closed = scenarioAdapter.execute(closeRequest);
        if (closed.status != research::ResearchExecutionStatus::Filled ||
            !closeTo(closed.fill.price, t.exitPrice) ||
            !closeTo(closed.snapshot.signedPositionQty, 0.0) ||
            !closeTo(closed.snapshot.walletBalance, scenario.finalEquity) ||
            !closeTo(closed.snapshot.equity, scenario.finalEquity) ||
            !closeTo(closed.snapshot.realizedTradingPnL, t.grossPnl) ||
            !closeTo(closed.snapshot.totalTradingFees, t.fees) ||
            !closeTo(t.netPnl, scenario.finalEquity - scenario.initialEquity))
            return false;

        if (expectGap && !closeTo(t.exitPrice, barOpen * (1.0 - slip)))
            return false;
        return true;
    };

    if (!verifyBarrierParity("stop-parity", 59900.0, 62000.0,
                             60000.0, 60100.0, 59800.0, true, false)) return 31;
    if (!verifyBarrierParity("target-parity", 59000.0, 60550.0,
                             60000.0, 60600.0, 59950.0, false, false)) return 32;
    if (!verifyBarrierParity("gap-stop-parity", 59900.0, 62000.0,
                             59800.0, 60000.0, 59700.0, true, true)) return 33;

    std::cout << "research ledger reconciliation tests passed\n";

    // Short position: two funding settlements and a partial close.
    // Verify signed funding, realized PnL, fees, and average-entry preservation.
    research::ResearchAccountLedger shortLedger(10000.0);
    if (!shortLedger.valid()) return 7;

    research::ResearchFill shortEntry;
    shortEntry.fillId = "short-entry";
    shortEntry.orderId = "short-order-entry";
    shortEntry.timestamp = 1000;
    shortEntry.quantity = 0.1;
    shortEntry.price = 60000.0;
    shortEntry.feeAmount = 3.0;
    shortEntry.isBuy = false;
    if (shortLedger.applyFill(shortEntry) != research::LedgerResult::Applied) return 8;
    if (!closeTo(shortLedger.snapshot().signedPositionQty, -0.1)) return 9;
    if (!shortLedger.markToMarket(59000.0)) return 10;

    const research::LedgerFundingEvent shortFunding1{"short-funding-1", 2000, 0.0001};
    if (shortLedger.applyFunding(shortFunding1) != research::LedgerResult::Applied) return 11;
    if (!closeTo(shortLedger.snapshot().cumulativeFunding, 0.59)) return 12;

    research::ResearchFill partialClose;
    partialClose.fillId = "short-partial-close";
    partialClose.orderId = "short-order-partial";
    partialClose.timestamp = 3000;
    partialClose.quantity = 0.04;
    partialClose.price = 58000.0;
    partialClose.feeAmount = 1.16;
    partialClose.isBuy = true;
    if (shortLedger.applyFill(partialClose) != research::LedgerResult::Applied) return 13;
    if (!closeTo(shortLedger.snapshot().signedPositionQty, -0.06) ||
        !closeTo(shortLedger.snapshot().averageEntryPrice, 60000.0) ||
        !closeTo(shortLedger.snapshot().realizedTradingPnL, 80.0)) return 14;

    if (!shortLedger.markToMarket(57000.0)) return 15;
    const research::LedgerFundingEvent shortFunding2{"short-funding-2", 4000, 0.0002};
    if (shortLedger.applyFunding(shortFunding2) != research::LedgerResult::Applied) return 16;
    if (!closeTo(shortLedger.snapshot().cumulativeFunding, 1.274)) return 17;

    research::ResearchFill shortExit;
    shortExit.fillId = "short-final-close";
    shortExit.orderId = "short-order-final";
    shortExit.timestamp = 5000;
    shortExit.quantity = 0.06;
    shortExit.price = 57000.0;
    shortExit.feeAmount = 1.71;
    shortExit.isBuy = true;
    if (shortLedger.applyFill(shortExit) != research::LedgerResult::Applied) return 18;

    const auto& shortSnapshot = shortLedger.snapshot();
    if (!closeTo(shortSnapshot.signedPositionQty, 0.0) ||
        !closeTo(shortSnapshot.averageEntryPrice, 0.0) ||
        !closeTo(shortSnapshot.realizedTradingPnL, 260.0) ||
        !closeTo(shortSnapshot.totalTradingFees, 5.87) ||
        !closeTo(shortSnapshot.cumulativeFunding, 1.274) ||
        !closeTo(shortSnapshot.walletBalance, 10255.404) ||
        !closeTo(shortSnapshot.equity, 10255.404)) {
        std::cerr << "short/partial-close reconciliation mismatch: wallet="
                  << shortSnapshot.walletBalance << '\n';
        return 19;
    }

    return 0;
}
