#include "research/TrendPullbackBreakoutStrategy.h"

#include <cstdint>
#include <iostream>

namespace {
market::KlineSeries makeSeries(const char* interval, std::int64_t step,
                               std::size_t count) {
    market::KlineSeries series;
    series.symbol = "BTCUSDT";
    series.interval = interval;
    double price = 100.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double open = price;
        price += 0.25;
        const double close = price;
        series.candles.push_back({static_cast<std::int64_t>(i) * step,
            static_cast<std::int64_t>(i + 1) * step - 1,
            open, close + 0.5, open - 0.5, close, 10.0});
    }
    return series;
}
}

int main() {
    const auto m15 = makeSeries("15m", 15LL * 60 * 1000, 80);
    const auto h1 = makeSeries("1h", 60LL * 60 * 1000, 40);
    const auto h4 = makeSeries("4h", 4LL * 60 * 60 * 1000, 20);
    research::TrendPullbackBreakoutConfig config;
    config.trendFastEma = 2;
    config.trendSlowEma = 3;
    config.pullbackEma = 2;
    config.atrPeriod = 2;
    config.pullbackLookback = 3;
    config.breakoutLookback = 3;
    config.minAtrPercent = 0.0;
    config.entryMode = research::TrendEntryMode::PullbackOnly;
    const auto signals = research::TrendPullbackBreakoutStrategy(config).generate(m15, h1, h4);
    if (signals.empty() || !signals.back().valid ||
        signals.back().side != research::TradeSide::Long ||
        !signals.back().pullbackDetected ||
        !(signals.back().signalClose > signals.back().trendEma) ||
        !(signals.back().strategyAtr > 0.0) ||
        !(signals.back().h1FastEma > signals.back().h1SlowEma) ||
        !(signals.back().h4FastEma > signals.back().h4SlowEma) ||
        !(signals.back().priorHigh > 0.0) ||
        !(signals.back().priorLow > 0.0) ||
        !(signals.back().swingLow > 0.0) ||
        !(signals.back().stopDistanceAtr > 0.0) ||
        !(signals.back().targetDistanceAtr > 0.0)) {
        std::cerr << "trend pullback signal audit fields failed\n";
        return 1;
    }
    auto breakoutM15 = m15;
    auto& last = breakoutM15.candles.back();
    last.close += 1.0;
    last.high += 1.0;
    research::TrendPullbackBreakoutConfig confirmedConfig = config;
    confirmedConfig.entryMode = research::TrendEntryMode::Combined;
    const auto confirmedSignals = research::TrendPullbackBreakoutStrategy(confirmedConfig)
        .generate(breakoutM15, h1, h4);
    if (confirmedSignals.empty() || !confirmedSignals.back().valid ||
        !confirmedSignals.back().pullbackDetected ||
        !confirmedSignals.back().breakoutConfirmed) {
        std::cerr << "combined pullback and breakout confirmation failed\n";
        return 2;
    }
    std::cout << "trend strategy audit tests passed\n";
    return 0;
}
