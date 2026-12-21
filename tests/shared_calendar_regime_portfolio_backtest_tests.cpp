#include "research/SharedCalendarRegimePortfolioBacktest.h"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace {
market::KlineSeries series(const std::string& interval, std::size_t count,
    std::int64_t duration, double step) {
    market::KlineSeries out;
    out.symbol = "BTCUSDT";
    out.interval = interval;
    double price = 30000.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double previous = price;
        price += step;
        market::Candle c;
        c.openTimeMs = static_cast<std::int64_t>(i) * duration;
        c.closeTimeMs = c.openTimeMs + duration - 1;
        c.open = previous; c.close = price;
        c.high = std::max(previous, price) + 5.0;
        c.low = std::min(previous, price) - 5.0;
        c.volume = 10.0;
        out.candles.push_back(c);
    }
    return out;
}

int testCalendarDecisionsExecuteOnLaterMinuteOpen() {
    auto monthly = series("1M", 30, 30LL * 86400000, 500.0);
    auto weekly = series("1w", 130, 7LL * 86400000, 100.0);
    auto daily = series("1d", 850, 86400000, 20.0);
    auto minute = series("1m", 850LL * 1440, 60000, 20.0 / 1440.0);

    research::SharedCalendarRegimePortfolioConfig config;
    config.classifier.monthly = {2, 3, 5, 2, 3};
    config.classifier.weekly = {2, 3, 5, 2, 3};
    config.classifier.daily = {2, 3, 5, 2, 3};
    config.trend.fastEmaPeriod = 3;
    config.trend.pullbackEmaPeriod = 5;
    config.trend.atrPeriod = 3;
    config.trend.swingLookback = 4;
    config.trend.minimumAtrPercent = 0.0;
    config.bounds.lookbackBars = 5;
    config.bounds.atrPeriod = 3;
    config.bounds.minimumHeightAtr = 2.0;
    config.execution.initialEquity = 500.0;
    config.execution.maxRiskFraction = 0.01;
    config.execution.maxGrossLeverage = 1.0;
    config.execution.takerFeeRate = 0.0005;
    config.execution.slippageBps = 2.0;

    const auto result = research::SharedCalendarRegimePortfolioBacktest{}.run(
        minute, monthly, weekly, daily, {}, config);
    if (!result.valid) {
        std::cerr << result.error << "\n";
        return 1;
    }
    if (result.decisions.size() != daily.candles.size() ||
        result.dailyRegimes.size() != daily.candles.size() ||
        !result.portfolio.valid) return 2;
    for (const auto& trade : result.portfolio.trades) {
        if (trade.entryBar >= minute.candles.size()) return 3;
        // Every entry must occur after a completed daily candle. The first
        // minute open cannot be an entry generated from a future daily close.
        if (minute.candles[trade.entryBar].openTimeMs <= daily.candles.front().closeTimeMs)
            return 4;
    }
    return 0;
}

int testRejectsMismatchedMinuteSymbol() {
    auto monthly = series("1M", 30, 30LL * 86400000, 500.0);
    auto weekly = series("1w", 130, 7LL * 86400000, 100.0);
    auto daily = series("1d", 850, 86400000, 20.0);
    auto minute = series("1m", 850LL * 1440, 60000, 20.0 / 1440.0);
    minute.symbol = "ETHUSDT";
    const auto result = research::SharedCalendarRegimePortfolioBacktest{}.run(
        minute, monthly, weekly, daily);
    if (result.valid || result.error !=
        "invalid_or_mismatched_calendar_shared_portfolio_input") return 1;
    return 0;
}
}

int main() {
    if (int result = testCalendarDecisionsExecuteOnLaterMinuteOpen()) {
        std::cerr << "shared calendar execution " << result << "\n";
        return 10 + result;
    }
    if (int result = testRejectsMismatchedMinuteSymbol()) {
        std::cerr << "input validation " << result << "\n";
        return 20 + result;
    }
    std::cout << "shared calendar regime portfolio tests passed\n";
    return 0;
}
