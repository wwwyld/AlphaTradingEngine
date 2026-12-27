#include "research/RegimePortfolioBacktest.h"
#include "research/ResearchAccountLedger.h"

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
    research::ResearchFill entry;
    entry.fillId = "reconcile-entry";
    entry.orderId = "reconcile-order-entry";
    entry.timestamp = bars.candles[trade.entryBar].openTimeMs;
    entry.quantity = trade.quantity;
    entry.price = trade.entryPrice;
    entry.feeAmount = trade.quantity * trade.entryPrice * 0.0005;
    entry.isBuy = true;
    if (ledger.applyFill(entry) != research::LedgerResult::Applied) return 2;

    if (!ledger.markToMarket(backtestFunding.markPrice)) return 3;
    const research::LedgerFundingEvent ledgerFunding{
        "reconcile-funding", backtestFunding.timestampMs, backtestFunding.fundingRate};
    if (ledger.applyFunding(ledgerFunding) != research::LedgerResult::Applied) return 4;

    research::ResearchFill exit;
    exit.fillId = "reconcile-exit";
    exit.orderId = "reconcile-order-exit";
    exit.timestamp = bars.candles[trade.exitBar].closeTimeMs;
    exit.quantity = trade.quantity;
    exit.price = trade.exitPrice;
    exit.feeAmount = trade.quantity * trade.exitPrice * 0.0005;
    exit.isBuy = false;
    if (ledger.applyFill(exit) != research::LedgerResult::Applied) return 5;

    const auto& snapshot = ledger.snapshot();
    if (!closeTo(snapshot.signedPositionQty, 0.0) ||
        !closeTo(snapshot.walletBalance, result.finalEquity) ||
        !closeTo(snapshot.equity, result.finalEquity) ||
        !closeTo(snapshot.realizedTradingPnL, trade.grossPnl) ||
        !closeTo(snapshot.totalTradingFees, trade.fees) ||
        !closeTo(snapshot.cumulativeFunding, trade.funding) ||
        !closeTo(trade.netPnl, result.finalEquity - result.initialEquity)) {
        std::cerr << "ledger/backtest reconciliation mismatch: "
                  << "backtest=" << result.finalEquity
                  << " ledger=" << snapshot.equity << '\n';
        return 6;
    }

    std::cout << "research ledger reconciliation tests passed\n";
    return 0;
}
