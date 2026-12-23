#include "research/SparrowLongStrategy.h"
#include "research/SparrowLongExecutionAdapter.h"
#include "research/Strategy001LongPortfolioAdapter.h"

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
    market::KlineSeries minute{"BTCUSDT", "1m", {}};
    for (std::size_t i = 0; i < 20; ++i) {
        const double px = 100.0 + static_cast<double>(i) * 0.1;
        minute.candles.push_back({
            static_cast<std::int64_t>(i) * 60000,
            static_cast<std::int64_t>(i + 1) * 60000 - 1,
            px, px + 0.2, px - 0.2, px + 0.05, 1.0
        });
    }
    market::KlineSeries aggregated;
    std::string aggregationError;
    assert(research::aggregateClosedMinuteBarsToFiveMinutes(
        minute, aggregated, &aggregationError));
    assert(aggregated.candles.size() == 4);
    assert(aggregated.candles[0].openTimeMs == 0);
    assert(aggregated.candles[0].closeTimeMs == 299999);
    assert(std::abs(aggregated.candles[0].volume - 5.0) < 1e-9);

    std::vector<research::SparrowLongEvent> manualSignals{
        {research::SparrowLongEventType::EnterLong, 0, 299999, 100.4, 100.1, 100.0, 99.0},
        {research::SparrowLongEventType::ExitLong, 1, 599999, 100.9, 100.2, 100.1, 100.3}
    };
    std::vector<research::SparrowLongExecutionEvent> mapped;
    assert(research::mapSparrowEventsToNextMinuteOpen(
        manualSignals, minute, mapped, &aggregationError));
    assert(mapped.size() == 2);
    assert(mapped[0].executionBar1m == 5);
    assert(mapped[0].executionOpenTimeMs == 300000);
    assert(mapped[0].executionOpenTimeMs > mapped[0].signalCloseTimeMs);
    assert(mapped[1].executionBar1m == 10);
    assert(mapped[1].executionOpenTimeMs == 600000);

    const auto officialPortfolio = research::buildStrategy001LongPortfolioEvents(
        minute, mapped, 10000.0, 0.01, 2.0);
    assert(officialPortfolio.valid);
    assert(officialPortfolio.orders.size() == 1);
    assert(officialPortfolio.exits.size() == 1);
    assert(officialPortfolio.orders.front().protectiveStopEnabled);
    assert(officialPortfolio.orders.front().roiScheduleEnabled);
    assert(std::abs(officialPortfolio.orders.front().roi0 - 0.05) < 1e-12);
    assert(std::abs(officialPortfolio.orders.front().roi20 - 0.04) < 1e-12);
    assert(std::abs(officialPortfolio.orders.front().roi30 - 0.03) < 1e-12);
    assert(std::abs(officialPortfolio.orders.front().roi60 - 0.01) < 1e-12);
    assert(officialPortfolio.exits.front().onlyIfProfitable);

    research::Strategy001LongPortfolioConfig tightened;
    tightened.stoplossFraction = 0.05;
    tightened.roi60 = 0.02;
    const auto tightenedPortfolio = research::buildStrategy001LongPortfolioEvents(
        minute, mapped, 10000.0, 0.01, 2.0, tightened);
    assert(tightenedPortfolio.valid);
    assert(tightenedPortfolio.orders.size() == 1);
    assert(std::abs(tightenedPortfolio.orders.front().stopPrice -
        (minute.candles[5].open * 1.0002 * 0.95)) < 1e-8);
    assert(std::abs(tightenedPortfolio.orders.front().roi60 - 0.02) < 1e-12);

    // Official Strategy001 conditions: EMA20/50 golden cross with a green
    // Heikin-Ashi candle above EMA20; EMA50/100 golden cross with a red
    // Heikin-Ashi candle below EMA20.
    market::KlineSeries officialM5{"BTCUSDT", "5m", {}};
    double officialClose = 100.0;
    for (std::size_t i = 0; i < 400; ++i) {
        if (i > 0) {
            const auto k = static_cast<double>(i - 1);
            const double drift = (i - 1 < 120 ? -0.15 : 0.2) +
                0.3 * std::sin(k * 0.4) + 0.3 * std::cos(k * 0.17);
            officialClose += drift;
        }
        const double officialOpen = i == 0
            ? officialClose : officialM5.candles.back().close;
        officialM5.candles.push_back({
            static_cast<std::int64_t>(i) * 300000,
            static_cast<std::int64_t>(i + 1) * 300000 - 1,
            officialOpen, std::max(officialOpen, officialClose) + 0.5,
            std::min(officialOpen, officialClose) - 0.5,
            officialClose, 10.0
        });
    }
    const auto officialEvents = research::Strategy001LongStrategy{}.generate(officialM5);
    const auto officialEntry = std::find_if(officialEvents.begin(), officialEvents.end(),
        [](const research::SparrowLongEvent& e) {
            return e.type == research::SparrowLongEventType::EnterLong;
        });
    const auto officialExit = std::find_if(officialEvents.begin(), officialEvents.end(),
        [](const research::SparrowLongEvent& e) {
            return e.type == research::SparrowLongEventType::ExitLong;
        });
    assert(officialEntry != officialEvents.end());
    assert(officialExit != officialEvents.end());
    assert(officialEntry->signalBar == 148);
    assert(officialExit->signalBar == 173);

    market::KlineSeries rangeGateM5{"BTCUSDT", "5m", {}};
    double rangeGateClose = 100.0;
    for (std::size_t i = 0; i < 19 * 48 + 120; ++i) {
        if (i < 13 * 48) {
            rangeGateClose = 100.0 - static_cast<double>(i) * 0.015;
        } else if (i < 19 * 48) {
            const double k = static_cast<double>(i - 13 * 48);
            rangeGateClose = 90.64 + 0.015 * std::sin(k * 0.15);
        } else {
            const double k = static_cast<double>(i - 19 * 48);
            rangeGateClose = 90.64 + std::min(k * 0.025, 1.5) +
                0.005 * std::sin(k * 0.4);
        }
        const double rangeGateOpen = i == 0
            ? rangeGateClose : rangeGateM5.candles.back().close;
        rangeGateM5.candles.push_back({
            static_cast<std::int64_t>(i) * 300000,
            static_cast<std::int64_t>(i + 1) * 300000 - 1,
            rangeGateOpen, std::max(rangeGateOpen, rangeGateClose) + 0.02,
            std::min(rangeGateOpen, rangeGateClose) - 0.02,
            rangeGateClose, 10.0
        });
    }
    const auto unfilteredRangeSignals =
        research::Strategy001LongStrategy{}.generate(rangeGateM5);
    const auto filteredRangeSignals =
        research::Strategy001LongStrategy{}.generate(rangeGateM5, true);
    const auto hasEntryAt914 = [](const auto& signals) {
        return std::any_of(signals.begin(), signals.end(),
            [](const research::SparrowLongEvent& e) {
                return e.type == research::SparrowLongEventType::EnterLong &&
                       e.signalBar == 914;
            });
    };
    assert(hasEntryAt914(unfilteredRangeSignals));
    assert(!hasEntryAt914(filteredRangeSignals));

    market::KlineSeries upImpulseGateM5{"BTCUSDT", "5m", {}};
    double upImpulseGateClose = 100.0;
    for (std::size_t i = 0; i < 19 * 48 + 120; ++i) {
        if (i < 13 * 48) {
            upImpulseGateClose = 100.0 - static_cast<double>(i) * 0.01;
        } else if (i < 19 * 48) {
            const double start = 100.0 -
                static_cast<double>(13 * 48 - 1) * 0.01;
            const double k = static_cast<double>(i - 13 * 48 + 1);
            upImpulseGateClose = start + k * (100.0 - start) / (6.0 * 48.0);
        } else {
            const double k = static_cast<double>(i - 19 * 48);
            const double base = 100.0;
            const double pullback = k < 30.0
                ? base - (k + 1.0) * 0.02
                : base - 0.6 + (k - 29.0) * 0.035;
            upImpulseGateClose = pullback + 0.003 * std::sin(k * 0.4);
        }
        const double upImpulseGateOpen = i == 0
            ? upImpulseGateClose : upImpulseGateM5.candles.back().close;
        upImpulseGateM5.candles.push_back({
            static_cast<std::int64_t>(i) * 300000,
            static_cast<std::int64_t>(i + 1) * 300000 - 1,
            upImpulseGateOpen, std::max(upImpulseGateOpen, upImpulseGateClose) + 0.02,
            std::min(upImpulseGateOpen, upImpulseGateClose) - 0.02,
            upImpulseGateClose, 10.0
        });
    }
    const auto unfilteredUpImpulseSignals =
        research::Strategy001LongStrategy{}.generate(upImpulseGateM5);
    const auto filteredUpImpulseSignals =
        research::Strategy001LongStrategy{}.generate(upImpulseGateM5, false, true);
    const auto hasEntryAt950 = [](const auto& signals) {
        return std::any_of(signals.begin(), signals.end(),
            [](const research::SparrowLongEvent& e) {
                return e.type == research::SparrowLongEventType::EnterLong &&
                       e.signalBar == 950;
            });
    };
    assert(hasEntryAt950(unfilteredUpImpulseSignals));
    assert(!hasEntryAt950(filteredUpImpulseSignals));

    std::cout << "sparrow_long_signal_tests_passed events=" << events.size()
              << " mapped=" << mapped.size() << "\\n";
    return 0;
}
