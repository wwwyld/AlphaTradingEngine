#include "research/RegimePortfolioBacktest.h"

#include <iostream>\n#include <cmath>
#include <vector>

int main() {
    research::RegimePortfolioBacktest runner;
    market::KlineSeries bars;
    bars.symbol = "BTCUSDT";
    bars.interval = "15m";
    bars.candles = {
        {0, 899999, 60000.0, 60100.0, 59900.0, 60050.0, 10.0},
        {900000, 1799999, 60050.0, 60200.0, 60000.0, 60100.0, 12.0}
    };
    const std::vector<market::Regime> regimes(2, market::Regime::Unknown);
    const std::vector<research::BacktestSignal> noSignals(2);
    const std::vector<research::FundingEvent> noFunding;

    auto valid = runner.run(bars, regimes, noSignals, noSignals, noSignals, noFunding);
    if (!valid.valid || valid.finalEquity != 10000.0 || valid.trades != 0) {
        std::cerr << "valid baseline config rejected\\n";
        return 1;
    }

    research::RegimeBacktestConfig excessiveRisk;
    excessiveRisk.riskFraction = 0.010001;
    if (runner.run(bars, regimes, noSignals, noSignals, noSignals,
                   noFunding, excessiveRisk).valid) {
        std::cerr << "risk fraction above 1% accepted\\n";
        return 2;
    }

    research::RegimeBacktestConfig excessiveLeverage;
    excessiveLeverage.maxLeverage = 1.000001;
    if (runner.run(bars, regimes, noSignals, noSignals, noSignals,
                   noFunding, excessiveLeverage).valid) {
        std::cerr << "leverage above 1x accepted\\n";
        return 3;
    }

    // Position sizing must reserve the full 1% risk budget for price loss,
    // both-side taker fees, and modeled slippage.
    auto tradeRegimes = regimes;
    tradeRegimes[0] = market::Regime::Uptrend;
    auto longSignals = noSignals;
    longSignals[0] = {research::TradeSide::Long, 59000.0, 62000.0, true};
    research::RegimeBacktestConfig costConfig;
    costConfig.takerFeeRate = 0.0005;
    costConfig.slippageBps = 2.0;
    const auto costAware = runner.run(bars, tradeRegimes, longSignals,
                                      noSignals, noSignals, noFunding, costConfig);
    if (!costAware.valid || costAware.trades != 1) {
        std::cerr << "cost-aware sizing scenario did not produce one trade\\n";
        return 4;
    }
    const auto& trade = costAware.ledger.front();
    const double combinedNotionalPerUnit = trade.entryPrice + trade.stopPrice;
    const double modeledCostPerUnit = combinedNotionalPerUnit *
        (costConfig.takerFeeRate + costConfig.slippageBps / 10000.0);
    const double allInRisk = trade.quantity *
        (std::abs(trade.entryPrice - 59000.0) + modeledCostPerUnit);
    if (allInRisk > costConfig.initialEquity * costConfig.riskFraction + 1e-8) {
        std::cerr << "fees and slippage pushed stop risk above 1%\\n";
        return 5;
    }

    std::cout << "regime portfolio backtest tests passed\\n";
    return 0;
}
