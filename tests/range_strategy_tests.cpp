#include "research/RangeMeanReversionStrategy.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

namespace {
market::Candle candle(std::int64_t openTime, double open, double high, double low, double close,
                      std::int64_t duration) {
    return {openTime, openTime + duration - 1, open, high, low, close, 10.0};
}

market::KlineSeries contextSeries(const std::string& interval, std::int64_t duration) {
    market::KlineSeries series;
    series.symbol = "BTCUSDT";
    series.interval = interval;
    series.candles.push_back(candle(0, 100.0, 101.0, 99.0, 100.0, duration));
    return series;
}

market::KlineSeries makeRangeSeries(bool longSetup) {
    market::KlineSeries series;
    series.symbol = "BTCUSDT";
    series.interval = "15m";
    for (int i = 0; i < 13; ++i) {
        const double close = 100.0 + std::sin(static_cast<double>(i) * 1.7) * 0.35;
        series.candles.push_back(candle(i * 900000LL, close, close + 0.5,
                                         close - 0.5, close, 900000));
    }
    if (longSetup) {
        series.candles.push_back(candle(13 * 900000LL, 94.0, 95.0, 93.5, 94.0, 900000));
        series.candles.push_back(candle(14 * 900000LL, 99.0, 99.5, 98.5, 99.0, 900000));
    } else {
        series.candles.push_back(candle(13 * 900000LL, 106.0, 106.5, 105.0, 106.0, 900000));
        series.candles.push_back(candle(14 * 900000LL, 101.0, 101.5, 100.5, 101.0, 900000));
    }
    return series;
}
}

int main() {
    const auto h1 = contextSeries("1h", 3600000);
    const auto h4 = contextSeries("4h", 14400000);
    research::RangeMeanReversionConfig config;
    config.bandPeriod = 10;
    config.rsiPeriod = 5;
    config.atrPeriod = 5;
    config.stopLookback = 2;
    config.longRsiMax = 49.9;
    config.shortRsiMin = 50.1;
    config.minimumRewardRisk = 0.01;
    const research::RangeMeanReversionStrategy strategy(config);

    const auto longSignals = strategy.generate(makeRangeSeries(true), h1, h4);
    if (longSignals.empty() || !longSignals.back().valid ||
        longSignals.back().side != research::TradeSide::Long ||
        !(longSignals.back().stopPrice < 99.0) ||
        !(longSignals.back().targetPrice > 99.0) ||
        !longSignals.back().bandReentry ||
        !(longSignals.back().rsi <= config.longRsiMax) ||
        !(longSignals.back().bbLower < longSignals.back().bbMiddle) ||
        !(longSignals.back().bbMiddle < longSignals.back().bbUpper) ||
        !(longSignals.back().strategyAtr > 0.0) ||
        !(longSignals.back().stopDistanceAtr > 0.0) ||
        !(longSignals.back().targetDistanceAtr > 0.0)) {
        std::cerr << "long range re-entry signal failed\n";
        return 1;
    }

    const auto shortSignals = strategy.generate(makeRangeSeries(false), h1, h4);
    if (shortSignals.empty() || !shortSignals.back().valid ||
        shortSignals.back().side != research::TradeSide::Short ||
        !(shortSignals.back().stopPrice > 101.0) ||
        !(shortSignals.back().targetPrice < 101.0) ||
        !shortSignals.back().bandReentry ||
        !(shortSignals.back().rsi >= config.shortRsiMin) ||
        !(shortSignals.back().bbLower < shortSignals.back().bbMiddle) ||
        !(shortSignals.back().bbMiddle < shortSignals.back().bbUpper) ||
        !(shortSignals.back().strategyAtr > 0.0) ||
        !(shortSignals.back().stopDistanceAtr > 0.0) ||
        !(shortSignals.back().targetDistanceAtr > 0.0)) {
        std::cerr << "short range re-entry signal failed\n";
        return 2;
    }

    auto invalid = h1;
    invalid.symbol = "ETHUSDT";
    const auto invalidContextSignals = strategy.generate(makeRangeSeries(true), invalid, h4);
    if (std::any_of(invalidContextSignals.begin(), invalidContextSignals.end(),
                    [](const auto& signal) { return signal.valid; })) return 3;

    research::RangeMeanReversionConfig invalidConfig = config;
    invalidConfig.bandPeriod = 1;
    const auto invalidConfigSignals = research::RangeMeanReversionStrategy(invalidConfig)
        .generate(makeRangeSeries(true), h1, h4);
    if (std::any_of(invalidConfigSignals.begin(), invalidConfigSignals.end(),
                    [](const auto& signal) { return signal.valid; })) return 4;

    std::cout << "range strategy tests passed\n";
    return 0;
}
