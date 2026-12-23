#include "research/SparrowLongStrategy.h"
#include "research/SparrowLongExecutionAdapter.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cmath>
#include <iostream>

int main() {
    research::SparrowLongStrategy::Config config;
    config.entryFastPeriod = 2;
    config.entrySlowPeriod = 3;
    config.exitFastPeriod = 3;
    config.exitSlowPeriod = 5;
    research::SparrowLongStrategy strategy(config);

    market::KlineSeries wrongInterval{"BTCUSDT", "15m", {}};
    wrongInterval.candles.push_back({0, 899999, 100, 101, 99, 100, 1});
    assert(strategy.generate(wrongInterval).empty());

    market::KlineSeries m5{"BTCUSDT", "5m", {}};
    for (std::size_t i = 0; i < 80; ++i) {
        const double close = i < 20 ? 100.0 - static_cast<double>(i) * 0.4
            : (i < 45 ? 92.0 + static_cast<double>(i - 20) * 0.9
                      : 114.5 - static_cast<double>(i - 45) * 0.8);
        const double open = i == 0 ? close : m5.candles.back().close;
        m5.candles.push_back({
            static_cast<std::int64_t>(i) * 300000,
            static_cast<std::int64_t>(i + 1) * 300000 - 1,
            open, std::max(open, close) + 0.2,
            std::min(open, close) - 0.2, close, 10.0
        });
    }
    assert(m5.isValid());
    const auto events = strategy.generate(m5);
    for (const auto& event : events) {
        assert(event.signalBar < m5.candles.size());
        assert(event.signalCloseTimeMs == m5.candles[event.signalBar].closeTimeMs);
        assert(std::isfinite(event.ema20));
        assert(std::isfinite(event.ema50));
        assert(std::isfinite(event.ema100));
    }
    std::cout << "sparrow_long_signal_tests_passed events=" << events.size() << "\n";
    return 0;
}
