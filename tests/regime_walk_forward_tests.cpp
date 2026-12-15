#include "research/RegimeWalkForwardBacktest.h"

#include <cstdint>
#include <iostream>
#include <string>

namespace {
market::KlineSeries makeSeries(const std::string& interval, std::int64_t step,
                               std::size_t count) {
    market::KlineSeries series{"BTCUSDT", interval, {}};
    double price = 100.0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto openTime = static_cast<std::int64_t>(i) * step;
        const double open = price;
        price += (i % 17 < 12) ? 0.15 : -0.08;
        const double close = price;
        series.candles.push_back({openTime, openTime + step - 1,
            open, close + 0.2, open - 0.2, close, 10.0});
    }
    return series;
}
}

int main() {
    const auto m15 = makeSeries("15m", 15LL * 60 * 1000, 240);
    const auto h1 = makeSeries("1h", 60LL * 60 * 1000, 80);
    const auto h4 = makeSeries("4h", 4LL * 60 * 60 * 1000, 40);

    research::RegimeWalkForwardConfig config;
    config.trainBars = 80;
    config.testBars = 20;
    config.base.classifier.fastPeriod = 2;
    config.base.classifier.slowPeriod = 3;
    config.base.classifier.longPeriod = 4;
    config.base.classifier.atrPeriod = 2;
    config.base.classifier.structureLookback = 4;
    config.base.stateMachine.enterConfidence = 0.50;
    config.base.stateMachine.exitConfidence = 0.30;
    config.base.stateMachine.minAdvantage = 0.05;
    config.base.stateMachine.confirmBars = 1;
    config.base.stateMachine.cooldownBars = 0;

    const auto result = research::RegimeWalkForwardBacktest{}.run(
        m15, h1, h4, {}, config);
    if (!result.valid || result.folds != 8 || result.ledger.size() != 8 ||
        result.initialEquity != 10000.0 || result.finalEquity <= 0.0) {
        std::cerr << "regime walk-forward failed: " << result.error
                  << " folds=" << result.folds << "\n";
        return 1;
    }
    for (std::size_t i = 0; i < result.ledger.size(); ++i) {
        const auto& fold = result.ledger[i];
        if (fold.trainEnd != fold.testStart || fold.testEnd - fold.testStart != 20 ||
            (i > 0 && fold.testStart != result.ledger[i - 1].testEnd) ||
            fold.selectedCandidate >= 4) {
            std::cerr << "walk-forward fold boundary/selection invalid\n";
            return 2;
        }
    }

    auto invalid = config;
    invalid.trainBars = 0;
    const auto rejected = research::RegimeWalkForwardBacktest{}.run(
        m15, h1, h4, {}, invalid);
    if (rejected.valid || rejected.error.empty()) {
        std::cerr << "invalid walk-forward configuration must be rejected\n";
        return 3;
    }

    std::cout << "regime walk-forward tests passed\n";
    return 0;
}
