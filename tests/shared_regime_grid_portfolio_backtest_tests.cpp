#include "research/SharedRegimeGridPortfolioBacktest.h"

#include <iostream>

int main() {
    market::KlineSeries minute;
    minute.symbol = "BTCUSDT";
    minute.interval = "5m";
    minute.candles.push_back({0, 299999, 100.0, 101.0, 99.0, 100.0, 5.0});

    market::KlineSeries m15;
    m15.symbol = "BTCUSDT";
    m15.interval = "15m";
    m15.candles.push_back({0, 899999, 100.0, 101.0, 99.0, 100.0, 15.0});

    market::KlineSeries h1;
    h1.symbol = "BTCUSDT";
    h1.interval = "1h";
    h1.candles.push_back({0, 3599999, 100.0, 101.0, 99.0, 100.0, 60.0});

    market::KlineSeries h4;
    h4.symbol = "BTCUSDT";
    h4.interval = "4h";
    h4.candles.push_back({0, 14399999, 100.0, 101.0, 99.0, 100.0, 240.0});

    const auto rejected = research::SharedRegimeGridPortfolioBacktest{}.run(
        minute, m15, h1, h4, {});
    if (rejected.valid ||
        rejected.error != "invalid_or_mismatched_shared_regime_grid_input")
        return 1;

    std::cout << "shared regime-grid portfolio backtest tests passed\\n";
    return 0;
}
