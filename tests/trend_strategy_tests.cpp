#include "research/TrendPullbackBreakoutStrategy.h"\n#include "strategies/TrendStrategyAdapter.h"
#include <cmath>
#include <iostream>

namespace {
market::Candle makeCandle(long long openTime, long long duration,
                           double open, double high, double low, double close) {
    market::Candle c;
    c.openTimeMs = openTime;
    c.closeTimeMs = openTime + duration - 1;
    c.open = open;
    c.high = high;
    c.low = low;
    c.close = close;
    c.volume = 1.0;
    return c;
}

void buildTrendingData(market::KlineSeries& m15,
                       market::KlineSeries& h1,
                       market::KlineSeries& h4) {
    m15.symbol = h1.symbol = h4.symbol = "BTCUSDT";
    m15.interval = "15m"; h1.interval = "1h"; h4.interval = "4h";
    for (int i = 0; i < 1200; ++i) {
        const double close = 100.0 + 0.1 * i;
        m15.candles.push_back(makeCandle(
            static_cast<long long>(i) * 900000LL, 900000LL,
            close - 0.1, close + 0.5, close - 1.2, close));
    }
    // A confirmed 15m breakout above the previous 20-bar high.
    m15.candles.back() = makeCandle(
        1199LL * 900000LL, 900000LL, 220.4, 221.5, 219.8, 221.0);

    for (int i = 0; i < 310; ++i) {
        const double close = 100.0 + 0.4 * i;
        h1.candles.push_back(makeCandle(
            static_cast<long long>(i) * 3600000LL, 3600000LL,
            close - 0.1, close + 0.4, close - 0.4, close));
    }
    for (int i = 0; i < 80; ++i) {
        const double close = 100.0 + 1.6 * i;
        h4.candles.push_back(makeCandle(
            static_cast<long long>(i) * 14400000LL, 14400000LL,
            close - 0.2, close + 0.6, close - 0.6, close));
    }
}
}

int main() {
    // Insufficient history must not produce trades.
    market::KlineSeries shortM15, shortH1, shortH4;
    shortM15.symbol = shortH1.symbol = shortH4.symbol = "BTCUSDT";
    shortM15.interval = "15m"; shortH1.interval = "1h"; shortH4.interval = "4h";
    for (int i = 0; i < 30; ++i) {
        const double close = 100.0 + i;
        shortM15.candles.push_back(makeCandle(i * 900000LL, 900000LL,
            close - 0.2, close + 0.5, close - 0.5, close));
    }
    for (int i = 0; i < 20; ++i) {
        const double close = 100.0 + i;
        shortH1.candles.push_back(makeCandle(i * 3600000LL, 3600000LL,
            close - 0.2, close + 0.5, close - 0.5, close));
        shortH4.candles.push_back(makeCandle(i * 14400000LL, 14400000LL,
            close - 0.2, close + 0.5, close - 0.5, close));
    }
    const research::TrendPullbackBreakoutStrategy strategy;
    const auto warmup = strategy.generate(shortM15, shortH1, shortH4);
    if (warmup.size() != shortM15.candles.size()) return 1;
    for (const auto& signal : warmup) if (signal.valid) return 2;

    market::KlineSeries m15, h1, h4;
    buildTrendingData(m15, h1, h4);
    if (!m15.isValid() || !h1.isValid() || !h4.isValid()) return 3;
    const auto signals = strategy.generate(m15, h1, h4);
    if (signals.size() != m15.candles.size()) return 4;
    const auto& breakout = signals.back();
    if (!breakout.valid || breakout.side != research::TradeSide::Long) return 5;
    if (!(breakout.stopLoss > 0.0 && breakout.stopLoss < m15.candles.back().close)) return 6;
    if (!(breakout.takeProfit > m15.candles.back().close)) return 7;
    const double risk = m15.candles.back().close - breakout.stopLoss;
    const double reward = breakout.takeProfit - m15.candles.back().close;
    if (std::abs(reward / risk - 2.0) > 1e-9) return 8;
    const auto executionSignals = strategies::TrendStrategyAdapter::generate(m15, h1, h4);
    if (executionSignals.size() != m15.candles.size()) return 12;
    const auto& executionSignal = executionSignals.back();
    if (executionSignal.symbol != "BTCUSDT" ||
        executionSignal.action != SignalAction::BUY ||
        executionSignal.entryPrice != m15.candles.back().close ||
        executionSignal.stopPrice != breakout.stopLoss ||
        executionSignal.takeProfit != breakout.takeProfit ||
        executionSignal.qty != 0.0) return 13;

    // Higher-timeframe candles that close after the execution candle must not
    // alter that candle's signal (no future higher-timeframe leakage).
    auto futureH1 = h1;
    auto futureH4 = h4;
    for (int i = 310; i < 316; ++i) {
        const double close = 100.0 + 0.4 * i;
        futureH1.candles.push_back(makeCandle(i * 3600000LL, 3600000LL,
            close - 0.1, close + 0.4, close - 0.4, close));
    }
    for (int i = 80; i < 86; ++i) {
        const double close = 100.0 + 1.6 * i;
        futureH4.candles.push_back(makeCandle(i * 14400000LL, 14400000LL,
            close - 0.2, close + 0.6, close - 0.6, close));
    }
    const auto withFuture = strategy.generate(m15, futureH1, futureH4);
    if (!withFuture.back().valid ||
        withFuture.back().stopLoss != breakout.stopLoss ||
        withFuture.back().takeProfit != breakout.takeProfit) return 9;

    auto malformed = m15;
    malformed.candles[10].high = malformed.candles[10].low - 1.0;
    if (malformed.isValid()) return 10;
    const auto rejected = strategy.generate(malformed, h1, h4);
    for (const auto& signal : rejected) if (signal.valid) return 11;

    std::cout << "trend strategy tests passed\\n";
    return 0;
}
