#include "research/RegimePortfolioBacktest.h"

#include <iostream>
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

    std::cout << "regime portfolio backtest tests passed\\n";
    return 0;
}
