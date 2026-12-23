#pragma once

#include "market/Candle.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace research {

// G28 diagnostic only: simplified EMA-only long signal, not official Strategy001.
// Entry: EMA20 crosses above EMA50.
// Exit: EMA50 crosses below EMA100 AND the completed 5m candle is bearish.
// The full official EMA/Heikin-Ashi/ROI/stoploss port is Strategy001LongStrategy.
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

    SparrowLongStrategy() = default;
    explicit SparrowLongStrategy(Config config) : config_(config) {}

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


// Faithful signal rules from freqtrade/freqtrade-strategies Strategy001.py.
// Entry: EMA20 crosses above EMA50, HA close > EMA20, and green HA candle.
// Exit: EMA50 crosses above EMA100, HA close < EMA20, and red HA candle.
// ROI, stoploss, and exit_profit_only are applied by the portfolio executor.
class Strategy001LongStrategy {
public:
    std::vector<SparrowLongEvent> generate(
        const market::KlineSeries& m5,
        bool rejectFourHourRangeEntries = false,
        bool rejectFourHourUpImpulseEntries = false) const {
        std::vector<SparrowLongEvent> events;
        if (!m5.isValid() || m5.interval != "5m") return events;
        const auto fourHourRegimes = calculateFourHourRegimes(m5);

        constexpr std::size_t entryFastPeriod = 20;
        constexpr std::size_t entrySlowPeriod = 50;
        constexpr std::size_t exitSlowPeriod = 100;
        const auto ema20 = calculateEma(m5, entryFastPeriod);
        const auto ema50 = calculateEma(m5, entrySlowPeriod);
        const auto ema100 = calculateEma(m5, exitSlowPeriod);
        const auto heikin = calculateHeikinAshi(m5);

        for (std::size_t i = 1; i < m5.candles.size(); ++i) {
            if (!std::isfinite(ema20[i - 1]) ||
                !std::isfinite(ema50[i - 1]) ||
                !std::isfinite(ema20[i]) ||
                !std::isfinite(ema50[i]) ||
                !std::isfinite(ema100[i - 1]) ||
                !std::isfinite(ema100[i]) ||
                !std::isfinite(heikin[i].open) ||
                !std::isfinite(heikin[i].close)) continue;

            const auto& bar = m5.candles[i];
            const bool entryCross = ema20[i - 1] <= ema50[i - 1] &&
                                    ema20[i] > ema50[i];
            const bool greenAboveEma20 = heikin[i].close > ema20[i] &&
                                         heikin[i].open < heikin[i].close;
            const bool isRejectedRange = rejectFourHourRangeEntries &&
                i < fourHourRegimes.size() &&
                fourHourRegimes[i] == FourHourRegime::Range;
            const bool isRejectedUpImpulse = rejectFourHourUpImpulseEntries &&
                i < fourHourRegimes.size() &&
                fourHourRegimes[i] == FourHourRegime::UpImpulse;
            if (entryCross && greenAboveEma20 &&
                !isRejectedRange && !isRejectedUpImpulse) {
                events.push_back({SparrowLongEventType::EnterLong, i,
                    bar.closeTimeMs, bar.close, ema20[i], ema50[i], ema100[i]});
            }

            const bool exitCross = ema50[i - 1] <= ema100[i - 1] &&
                                   ema50[i] > ema100[i];
            const bool redBelowEma20 = heikin[i].close < ema20[i] &&
                                       heikin[i].open > heikin[i].close;
            if (exitCross && redBelowEma20) {
                events.push_back({SparrowLongEventType::ExitLong, i,
                    bar.closeTimeMs, bar.close, ema20[i], ema50[i], ema100[i]});
            }
        }
        return events;
    }

private:
    enum class FourHourRegime { Unknown, UpImpulse, DownImpulse, Range, Transition };

    struct FourHourCandle {
        std::int64_t openTimeMs = 0;
        std::int64_t closeTimeMs = 0;
        double open = 0.0;
        double high = 0.0;
        double low = 0.0;
        double close = 0.0;
    };

    static std::vector<FourHourRegime> calculateFourHourRegimes(
        const market::KlineSeries& m5) {
        constexpr std::int64_t fourHoursMs = 4LL * 60LL * 60LL * 1000LL;
        constexpr std::int64_t fiveMinutesMs = 5LL * 60LL * 1000LL;
        constexpr std::size_t barsPerFourHours = 48;
        std::vector<FourHourCandle> four;
        std::size_t i = 0;
        while (i + barsPerFourHours <= m5.candles.size()) {
            const auto bucket = m5.candles[i].openTimeMs / fourHoursMs;
            const auto expectedOpen = bucket * fourHoursMs;
            bool complete = m5.candles[i].openTimeMs == expectedOpen;
            for (std::size_t j = 0; complete && j < barsPerFourHours; ++j) {
                const auto& candle = m5.candles[i + j];
                complete = candle.openTimeMs == expectedOpen +
                        static_cast<std::int64_t>(j) * fiveMinutesMs &&
                    candle.closeTimeMs == candle.openTimeMs + fiveMinutesMs - 1;
            }
            if (!complete) {
                ++i;
                continue;
            }
            FourHourCandle bar;
            bar.openTimeMs = expectedOpen;
            bar.closeTimeMs = expectedOpen + fourHoursMs - 1;
            bar.open = m5.candles[i].open;
            bar.high = m5.candles[i].high;
            bar.low = m5.candles[i].low;
            bar.close = m5.candles[i + barsPerFourHours - 1].close;
            for (std::size_t j = 0; j < barsPerFourHours; ++j) {
                bar.high = std::max(bar.high, m5.candles[i + j].high);
                bar.low = std::min(bar.low, m5.candles[i + j].low);
            }
            four.push_back(bar);
            i += barsPerFourHours;
        }

        std::vector<FourHourRegime> regimes(m5.candles.size(), FourHourRegime::Unknown);
        for (std::size_t k = 0; k < m5.candles.size(); ++k) {
            const auto it = std::upper_bound(four.begin(), four.end(),
                m5.candles[k].closeTimeMs,
                [](std::int64_t time, const FourHourCandle& bar) {
                    return time < bar.closeTimeMs;
                });
            if (it == four.begin()) continue;
            const auto index = static_cast<std::size_t>(it - four.begin() - 1);
            if (index < 18) continue;

            const double close = four[index].close;
            const double close24 = four[index - 6].close;
            const double ret24 = close / close24 - 1.0;
            double path = 0.0;
            for (std::size_t j = index - 5; j <= index; ++j)
                path += std::abs(four[j].close / four[j - 1].close - 1.0);
            const double efficiency = std::abs(ret24) / (path > 0.0 ? path : 1e-12);

            if (ret24 >= 0.02 && efficiency >= 0.42)
                regimes[k] = FourHourRegime::UpImpulse;
            else if (ret24 <= -0.02 && efficiency >= 0.42)
                regimes[k] = FourHourRegime::DownImpulse;
            else if (std::abs(ret24) <= 0.0075 && efficiency <= 0.32)
                regimes[k] = FourHourRegime::Range;
            else
                regimes[k] = FourHourRegime::Transition;
        }
        return regimes;
    }

    struct HeikinAshiCandle {
        double open = 0.0;
        double close = 0.0;
    };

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

    static std::vector<HeikinAshiCandle> calculateHeikinAshi(
        const market::KlineSeries& series) {
        std::vector<HeikinAshiCandle> values(series.candles.size());
        for (std::size_t i = 0; i < series.candles.size(); ++i) {
            const auto& c = series.candles[i];
            values[i].close = (c.open + c.high + c.low + c.close) / 4.0;
            values[i].open = i == 0
                ? (c.open + c.close) / 2.0
                : (values[i - 1].open + values[i - 1].close) / 2.0;
        }
        return values;
    }
};

} // namespace research
