#pragma once

#include "market/Candle.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace research {

// Causal 5m implementation of the Sparrow/Strategy001 long-side signal.
// Entry: EMA20 crosses above EMA50.
// Exit: EMA50 crosses below EMA100 AND the completed 5m candle is bearish.
// Events are timestamped at the signal candle close; execution must occur at
// the first 1m open strictly after that timestamp.
enum class SparrowLongEventType { EnterLong, ExitLong };

struct SparrowLongEvent {
    SparrowLongEventType type = SparrowLongEventType::EnterLong;
    std::size_t signalBar = 0;
    std::int64_t signalCloseTimeMs = 0;
    double signalClose = 0.0;
    double ema20 = 0.0;
    double ema50 = 0.0;
    double ema100 = 0.0;
};

class SparrowLongStrategy {
public:
    struct Config {
        std::size_t entryFastPeriod = 20;
        std::size_t entrySlowPeriod = 50;
        std::size_t exitFastPeriod = 50;
        std::size_t exitSlowPeriod = 100;
    };

    SparrowLongStrategy() = default;\n    explicit SparrowLongStrategy(Config config) : config_(config) {}

    std::vector<SparrowLongEvent> generate(const market::KlineSeries& m5) const {
        std::vector<SparrowLongEvent> events;
        if (!m5.isValid() || m5.interval != "5m" ||
            config_.entryFastPeriod == 0 ||
            config_.entrySlowPeriod <= config_.entryFastPeriod ||
            config_.exitFastPeriod == 0 ||
            config_.exitSlowPeriod <= config_.exitFastPeriod) return events;

        const auto fastEntry = calculateEma(m5, config_.entryFastPeriod);
        const auto slowEntry = calculateEma(m5, config_.entrySlowPeriod);
        const auto fastExit = calculateEma(m5, config_.exitFastPeriod);
        const auto slowExit = calculateEma(m5, config_.exitSlowPeriod);

        for (std::size_t i = 1; i < m5.candles.size(); ++i) {
            if (!std::isfinite(fastEntry[i - 1]) ||
                !std::isfinite(slowEntry[i - 1]) ||
                !std::isfinite(fastEntry[i]) ||
                !std::isfinite(slowEntry[i]) ||
                !std::isfinite(fastExit[i - 1]) ||
                !std::isfinite(slowExit[i - 1]) ||
                !std::isfinite(fastExit[i]) ||
                !std::isfinite(slowExit[i])) continue;

            const auto& bar = m5.candles[i];
            if (fastEntry[i - 1] <= slowEntry[i - 1] &&
                fastEntry[i] > slowEntry[i]) {
                events.push_back({SparrowLongEventType::EnterLong, i,
                    bar.closeTimeMs, bar.close, fastEntry[i], slowEntry[i],
                    slowExit[i]});
            }
            if (fastExit[i - 1] >= slowExit[i - 1] &&
                fastExit[i] < slowExit[i] && bar.close < bar.open) {
                events.push_back({SparrowLongEventType::ExitLong, i,
                    bar.closeTimeMs, bar.close, fastEntry[i], fastExit[i],
                    slowExit[i]});
            }
        }
        return events;
    }

private:
    static std::vector<double> calculateEma(const market::KlineSeries& series,
                                            std::size_t period) {
        std::vector<double> values(series.candles.size(),
            std::numeric_limits<double>::quiet_NaN());
        if (period == 0 || series.candles.size() < period) return values;
        double seed = 0.0;
        for (std::size_t i = 0; i < period; ++i)
            seed += series.candles[i].close;
        values[period - 1] = seed / static_cast<double>(period);
        const double alpha = 2.0 / (static_cast<double>(period) + 1.0);
        for (std::size_t i = period; i < series.candles.size(); ++i)
            values[i] = alpha * series.candles[i].close +
                        (1.0 - alpha) * values[i - 1];
        return values;
    }

    Config config_;
};

} // namespace research
