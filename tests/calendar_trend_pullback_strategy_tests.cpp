#include "research/CalendarTrendPullbackStrategy.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

namespace {
market::KlineSeries dailySeries() {
    market::KlineSeries series;
    series.symbol = "BTCUSDT";
    series.interval = "1d";
    double price = 30000.0;
    for (int i = 0; i < 240; ++i) {
        const double previous = price;
        // Gradual bullish drift with recurring shallow pullbacks.
        price += (i % 9 == 0 ? -35.0 : 65.0);
        market::Candle candle;
        candle.openTimeMs = static_cast<std::int64_t>(i) * 86400000LL;
        candle.closeTimeMs = candle.openTimeMs + 86399999LL;
        candle.open = previous;
        candle.close = price;
        candle.high = std::max(previous, price) + 25.0;
        candle.low = std::min(previous, price) - 25.0;
        candle.volume = 100.0;
        series.candles.push_back(candle);
    }
    return series;
}

int testRejectsMismatchedDecisionSeries() {
    auto daily = dailySeries();
    std::vector<market::CalendarRegimeDecision> decisions(1);
    research::CalendarTrendPullbackStrategy strategy;
    if (!strategy.generate(daily, decisions).empty()) return 1;
    return 0;
}

int testOnlyUsesDailyCalendarDecisions() {
    auto daily = dailySeries();
    std::vector<market::CalendarRegimeDecision> decisions(daily.candles.size());
    for (std::size_t i = 0; i < decisions.size(); ++i) {
        decisions[i].valid = true;
        decisions[i].dailyIndex = i;
        decisions[i].combinedScores.values[0] = 0.95;
        decisions[i].combinedScores.values[1] = 0.02;
        decisions[i].combinedScores.values[2] = 0.03;
    }
    research::CalendarTrendPullbackConfig config;
    config.fastEmaPeriod = 3;
    config.pullbackEmaPeriod = 5;
    config.atrPeriod = 3;
    config.swingLookback = 4;
    config.minimumAtrPercent = 0.0;
    research::CalendarTrendPullbackStrategy strategy(config);
    const auto signals = strategy.generate(daily, decisions);
    if (signals.size() != daily.candles.size()) return 1;
    std::size_t count = 0;
    for (std::size_t i = 0; i < signals.size(); ++i) {
        if (!signals[i].valid) continue;
        ++count;
        if (signals[i].side != research::TradeSide::Long ||
            signals[i].signalClose != daily.candles[i].close ||
            !(signals[i].stopPrice < signals[i].signalClose) ||
            !(signals[i].targetPrice > signals[i].signalClose) ||
            !signals[i].pullbackDetected) return 2;
    }
    if (count == 0) return 3;
    return 0;
}

int testRejectsNonPositiveShortTarget() {
    market::KlineSeries daily;
    daily.symbol = "BTCUSDT";
    daily.interval = "1d";
    double price = 300000.0;
    for (int i = 0; i < 48; ++i) {
        const double previous = price;
        price -= 1000.0;
        market::Candle candle;
        candle.openTimeMs = static_cast<std::int64_t>(i) * 86400000LL;
        candle.closeTimeMs = candle.openTimeMs + 86399999LL;
        candle.open = previous;
        candle.close = price;
        candle.high = std::max(previous, price) + 50.0;
        candle.low = std::min(previous, price) - 50.0;
        candle.volume = 100.0;
        daily.candles.push_back(candle);
    }
    daily.candles[16].high = 1000000.0;
    std::vector<market::CalendarRegimeDecision> decisions(daily.candles.size());
    for (std::size_t i = 0; i < decisions.size(); ++i) {
        decisions[i].valid = true;
        decisions[i].dailyIndex = i;
        decisions[i].combinedScores.values[0] = 0.02;
        decisions[i].combinedScores.values[1] = 0.95;
        decisions[i].combinedScores.values[2] = 0.03;
    }
    research::CalendarTrendPullbackConfig config;
    config.fastEmaPeriod = 3;
    config.pullbackEmaPeriod = 5;
    config.atrPeriod = 3;
    config.swingLookback = 4;
    config.minimumAtrPercent = 0.0;
    research::CalendarTrendPullbackStrategy strategy(config);
    const auto signals = strategy.generate(daily, decisions);
    if (signals.size() != daily.candles.size()) return 1;
    for (const auto& signal : signals) {
        if (signal.valid && (!std::isfinite(signal.targetPrice) ||
            signal.targetPrice <= 0.0)) return 2;
    }
    return 0;
}

}

int main() {
    if (int result = testRejectsMismatchedDecisionSeries()) {
        std::cerr << "series validation " << result << "\n"; return 10 + result;
    }
    if (int result = testOnlyUsesDailyCalendarDecisions()) {
        std::cerr << "daily signal generation " << result << "\n"; return 20 + result;
    }
    if (int result = testRejectsNonPositiveShortTarget()) {
        std::cerr << "non-positive short target " << result << "\n"; return 30 + result;
    }
    std::cout << "calendar trend strategy tests passed\n";
    return 0;
}
