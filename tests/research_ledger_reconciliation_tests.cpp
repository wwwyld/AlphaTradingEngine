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
