#include "market/CalendarRegimeClassifier.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

namespace {
market::KlineSeries makeSeries(const std::string& interval, std::size_t count,
                               std::int64_t durationMs, bool up) {
    market::KlineSeries series;
    series.symbol = "BTCUSDT";
    series.interval = interval;
    double price = 30000.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double previous = price;
        price += up ? 30.0 : -20.0;
        market::Candle candle;
        candle.openTimeMs = static_cast<std::int64_t>(i) * durationMs;
        candle.closeTimeMs = candle.openTimeMs + durationMs - 1;
        candle.open = previous;
        candle.close = price;
        candle.high = std::max(previous, price) + 10.0;
        candle.low = std::min(previous, price) - 10.0;
        candle.volume = 1.0;
        series.candles.push_back(candle);
    }
    return series;
}

market::CalendarRegimeClassifierConfig shortWarmupConfig() {
    market::CalendarRegimeClassifierConfig config;
    config.monthly = {2, 3, 5, 2, 3};
    config.weekly = {2, 3, 5, 2, 3};
    config.daily = {2, 3, 5, 2, 3};
    return config;
}

int testIndependentCalendarInputsAndWarmup() {
    const auto monthly = makeSeries("1M", 24, 30LL * 86400000, true);
    const auto weekly = makeSeries("1w", 110, 7LL * 86400000, true);
    const auto daily = makeSeries("1d", 760, 86400000, true);
    market::CalendarRegimeClassifier classifier(shortWarmupConfig());
    std::vector<market::CalendarRegimeDecision> decisions;
    std::string error;
    if (!classifier.build(monthly, weekly, daily, decisions, &error)) return 1;
    if (decisions.size() != daily.candles.size()) return 2;
    if (decisions.front().valid) return 3;
    const auto& last = decisions.back();
    if (!last.valid || last.monthlyIndex >= monthly.candles.size() ||
        last.weeklyIndex >= weekly.candles.size() ||
        last.dailyIndex != daily.candles.size() - 1) return 4;
    if (last.combinedScores.strongest() != market::Regime::Uptrend) return 5;
    return 0;
}

int testFlatMarketScoresAsRange() {
    auto monthly = makeSeries("1M", 24, 30LL * 86400000, true);
    auto weekly = makeSeries("1w", 110, 7LL * 86400000, true);
    auto daily = makeSeries("1d", 760, 86400000, true);
    const auto flatten = [](market::KlineSeries& series) {
        for (auto& candle : series.candles) {
            candle.open = 30000.0;
            candle.high = 30010.0;
            candle.low = 29990.0;
            candle.close = 30000.0;
        }
    };
    flatten(monthly);
    flatten(weekly);
    flatten(daily);
    market::CalendarRegimeClassifier classifier(shortWarmupConfig());
    std::vector<market::CalendarRegimeDecision> decisions;
    if (!classifier.build(monthly, weekly, daily, decisions)) return 1;
    const auto& last = decisions.back();
    if (!last.valid ||
        last.monthlyScores.strongest() != market::Regime::Range ||
        last.weeklyScores.strongest() != market::Regime::Range ||
        last.dailyScores.strongest() != market::Regime::Range ||
        last.combinedScores.strongest() != market::Regime::Range) return 2;
    return 0;
}

int testAtrNormalizedDiagnostics() {
    const auto daily = makeSeries("1d", 760, 86400000, true);
    market::RegimeClassifier classifier({2, 3, 5, 2, 3});
    const auto features = classifier.extract(daily);
    if (!features.valid || !(features.atrPercent > 0.0)) return 1;
    const double expectedSlope = features.emaLongSlope /
        (features.atrPercent * std::sqrt(10.0));
    const double expectedSpread = features.emaSpread / features.atrPercent;
    if (std::abs(features.emaLongSlopeAtr - expectedSlope) > 1e-10) return 2;
    if (std::abs(features.emaSpreadAtr - expectedSpread) > 1e-10) return 3;
    if (!std::isfinite(features.emaLongSlopeAtr) ||
        !std::isfinite(features.emaSpreadAtr)) return 4;
    return 0;
}

int testAtrNormalizedCacheParity() {
    const auto daily = makeSeries("1d", 760, 86400000, false);
    market::RegimeClassifier classifier({2, 3, 5, 2, 3});
    const auto cache = classifier.prepare(daily);
    const auto index = daily.candles.size() - 1;
    const auto direct = classifier.extractAt(daily, index);
    const auto cached = classifier.extractAt(daily, index, &cache);
    if (!direct.valid || !cached.valid) return 1;
    if (std::abs(direct.emaLongSlopeAtr - cached.emaLongSlopeAtr) > 1e-12) return 2;
    if (std::abs(direct.emaSpreadAtr - cached.emaSpreadAtr) > 1e-12) return 3;
    if (std::abs(direct.atrPercent - cached.atrPercent) > 1e-12) return 4;
    return 0;
}


int testIndependentRangeDiagnostics() {
    auto alternating = makeSeries("1d", 760, 86400000, true);
    double price = 30000.0;
    for (std::size_t i = 0; i < alternating.candles.size(); ++i) {
        const double previous = price;
        price += (i % 2 == 0) ? 30.0 : -30.0;
        auto& candle = alternating.candles[i];
        candle.open = previous;
        candle.close = price;
        candle.high = std::max(previous, price) + 10.0;
        candle.low = std::min(previous, price) - 10.0;
    }
    market::RegimeClassifier classifier({2, 3, 5, 2, 20});
    const auto rangeFeatures = classifier.extract(alternating);
    const auto trendFeatures = classifier.extract(makeSeries("1d", 760, 86400000, true));
    if (!rangeFeatures.valid || !trendFeatures.valid) return 1;
    if (!(rangeFeatures.directionalFlipRatio > 0.8)) return 2;
    if (trendFeatures.directionalFlipRatio != 0.0) return 3;
    if (!(rangeFeatures.rangeWidthAtr > 0.0) ||
        !std::isfinite(rangeFeatures.rangeWidthAtr)) return 4;
    if (!(rangeFeatures.atrSwingReversals >= 5.0)) return 5;
    if (trendFeatures.atrSwingReversals != 0.0) return 6;
    return 0;
}

int testNoFutureCalendarCandleLeakage() {
    auto monthly = makeSeries("1M", 24, 30LL * 86400000, true);
    auto weekly = makeSeries("1w", 110, 7LL * 86400000, true);
    auto daily = makeSeries("1d", 760, 86400000, true);
    // Force a monthly close after the final daily decision. It must not be selected.
    monthly.candles.back().closeTimeMs = daily.candles.back().closeTimeMs + 1000;
    market::CalendarRegimeClassifier classifier(shortWarmupConfig());
    std::vector<market::CalendarRegimeDecision> decisions;
    if (!classifier.build(monthly, weekly, daily, decisions)) return 1;
    const auto& last = decisions.back();
    if (!last.valid || last.monthlyIndex != monthly.candles.size() - 2) return 2;
    return 0;
}

int testRejectsWrongIntervalsAndUnorderedCloses() {
    auto monthly = makeSeries("1M", 24, 30LL * 86400000, true);
    auto weekly = makeSeries("1w", 110, 7LL * 86400000, true);
    auto daily = makeSeries("1d", 760, 86400000, true);
    market::CalendarRegimeClassifier classifier(shortWarmupConfig());
    std::vector<market::CalendarRegimeDecision> decisions;
    weekly.interval = "4h";
    if (classifier.build(monthly, weekly, daily, decisions)) return 1;
    weekly.interval = "1w";
    weekly.candles[10].closeTimeMs = weekly.candles[9].closeTimeMs;
    if (classifier.build(monthly, weekly, daily, decisions)) return 2;
    if (!decisions.empty()) return 3;
    return 0;
}
}

int main() {
    if (int result = testIndependentCalendarInputsAndWarmup()) {
        std::cerr << "calendar inputs " << result << "\n"; return 10 + result;
    }
    if (int result = testFlatMarketScoresAsRange()) {
        std::cerr << "flat market range classification " << result << "\\n"; return 15 + result;
    }
    if (int result = testAtrNormalizedDiagnostics()) {
        std::cerr << "ATR-normalized diagnostics " << result << "\\n"; return 18 + result;
    }
    if (int result = testAtrNormalizedCacheParity()) {
        std::cerr << "ATR-normalized cache parity " << result << "\\n"; return 19 + result;
    }
    if (int result = testIndependentRangeDiagnostics()) {
        std::cerr << "independent range diagnostics " << result << "\\n"; return 22 + result;
    }
    if (int result = testNoFutureCalendarCandleLeakage()) {
        std::cerr << "calendar causality " << result << "\n"; return 20 + result;
    }
    if (int result = testRejectsWrongIntervalsAndUnorderedCloses()) {
        std::cerr << "calendar validation " << result << "\n"; return 30 + result;
    }
    std::cout << "calendar regime classifier tests passed\n";
    return 0;
}
