#include "research/RegimeStrategyBacktest.h"

#include <cmath>
#include <iostream>
#include <vector>

namespace {
market::KlineSeries makeSeries(const std::string& interval, std::int64_t stepMs,
                               std::size_t count) {
    market::KlineSeries series{"BTCUSDT", interval, {}};
    double price = 100.0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto openTime = static_cast<std::int64_t>(i) * stepMs;
        const double open = price;
        price += 0.2;
        const double close = price;
        series.candles.push_back({openTime, openTime + stepMs - 1,
                                  open, close + 0.1, open - 0.1, close, 10.0});
    }
    return series;
}
}

int main() {
    const auto m15 = makeSeries("15m", 15LL * 60 * 1000, 160);
    const auto h1 = makeSeries("1h", 60LL * 60 * 1000, 40);
    const auto h4 = makeSeries("4h", 4LL * 60 * 60 * 1000, 10);

    research::RegimeStrategyBacktestConfig config;
    if (config.trend.rewardRisk != 2.5) {
        std::cerr << "default trend reward/risk must match the 2.5 system target\\n";
        return 5;
    }
    config.classifier.fastPeriod = 2;
    config.classifier.slowPeriod = 3;
    config.classifier.longPeriod = 4;
    config.classifier.atrPeriod = 2;
    config.classifier.structureLookback = 4;
    config.stateMachine.enterConfidence = 0.50;
    config.stateMachine.exitConfidence = 0.30;
    config.stateMachine.minAdvantage = 0.05;
    config.stateMachine.confirmBars = 1;
    config.stateMachine.cooldownBars = 0;

    const auto result = research::RegimeStrategyBacktest{}.run(m15, h1, h4, {}, config);
    if (!result.valid || result.regimes.size() != m15.candles.size() ||
        result.unknownBars == m15.candles.size() || !result.portfolio.valid) {
        std::cerr << "historical regime strategy replay failed: " << result.error << "\n";
        return 1;
    }

    auto baselineConfig = config;
    baselineConfig.useDecisionMatrix = false;
    const auto baseline = research::RegimeStrategyBacktest{}.run(
        m15, h1, h4, {}, baselineConfig);
    if (!baseline.valid || baseline.regimes != result.regimes) {
        std::cerr << "matrix-disabled baseline must use identical regime decisions\n";
        return 6;
    }

    // Mutating only future candles must not change decisions already made.
    auto changedH1 = h1;
    auto changedH4 = h4;
    changedH1.candles.back().close += 1000.0;
    changedH1.candles.back().high += 1000.0;
    changedH4.candles.back().close += 2000.0;
    changedH4.candles.back().high += 2000.0;
    const auto changed = research::RegimeStrategyBacktest{}.run(
        m15, changedH1, changedH4, {}, config);
    if (!changed.valid || changed.regimes.size() != result.regimes.size()) {
        std::cerr << "future mutation replay failed\n";
        return 2;
    }
    const std::size_t cutoff = 100;
    for (std::size_t i = 0; i < cutoff; ++i) {
        if (result.regimes[i] != changed.regimes[i]) {
            std::cerr << "future candle leaked into an earlier regime decision at bar "
                      << i << "\n";
            return 3;
        }
    }

    auto mismatched = h1;
    mismatched.symbol = "ETHUSDT";
    const auto rejected = research::RegimeStrategyBacktest{}.run(
        m15, mismatched, h4, {}, config);
    if (rejected.valid || rejected.error != "invalid_or_mismatched_market_series") {
        std::cerr << "mismatched symbols must be rejected\n";
        return 4;
    }

    std::cout << "historical regime strategy replay tests passed\n";
    return 0;
}
