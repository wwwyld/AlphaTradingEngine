#include "strategies/TrendPullbackBreakoutStrategy.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
bool validCandle(const Candle& c) {
    return std::isfinite(c.open) && std::isfinite(c.high) &&
           std::isfinite(c.low) && std::isfinite(c.close) &&
           c.open > 0.0 && c.high > 0.0 && c.low > 0.0 && c.close > 0.0 &&
           c.high >= std::max(c.open, c.close) &&
           c.low <= std::min(c.open, c.close) && c.high >= c.low;
}
}

double TrendPullbackBreakoutStrategy::ema(const std::vector<Candle>& candles, std::size_t period) {
    if (candles.size() < period || period == 0) return 0.0;
    const double alpha = 2.0 / (static_cast<double>(period) + 1.0);
    double value = candles[candles.size() - period].close;
    for (std::size_t i = candles.size() - period + 1; i < candles.size(); ++i)
        value = alpha * candles[i].close + (1.0 - alpha) * value;
    return value;
}

std::optional<Signal> TrendPullbackBreakoutStrategy::onMarketData(const MarketData& tick) {
    if (tick.symbol != "BTCUSDT" || !std::isfinite(tick.markPrice) || tick.markPrice <= 0.0)
        return std::nullopt;
    if (tick.candles15m.size() < 30 || tick.candles1h.size() < 50 || tick.candles4h.size() < 50)
        return std::nullopt;

    const auto validSeries = [](const std::vector<Candle>& bars) {
        return std::all_of(bars.begin(), bars.end(), validCandle);
    };
    if (!validSeries(tick.candles15m) || !validSeries(tick.candles1h) ||
        !validSeries(tick.candles4h)) return std::nullopt;

    const double ema20_4h = ema(tick.candles4h, 20);
    const double ema50_4h = ema(tick.candles4h, 50);
    const double ema20_1h = ema(tick.candles1h, 20);
    const double ema50_1h = ema(tick.candles1h, 50);
    const bool bullish = ema20_4h > ema50_4h && ema20_1h > ema50_1h;
    const bool bearish = ema20_4h < ema50_4h && ema20_1h < ema50_1h;
    if (!bullish && !bearish) return std::nullopt;

    const auto& bars = tick.candles15m;
    const double ema20_15m = ema(bars, 20);
    const Candle& latest = bars.back();
    if (latest.openTimeMs == lastSignalCandleOpenTimeMs_) return std::nullopt;
    const std::size_t lookback = 10;
    double priorHigh = 0.0;
    double priorLow = std::numeric_limits<double>::max();
    for (std::size_t i = bars.size() - lookback - 1; i < bars.size() - 1; ++i) {
        priorHigh = std::max(priorHigh, bars[i].high);
        priorLow = std::min(priorLow, bars[i].low);
    }

    bool hadLongPullback = false;
    bool hadShortPullback = false;
    const std::size_t pullbackStart = bars.size() > 5 ? bars.size() - 5 : 0;
    for (std::size_t i = pullbackStart; i + 1 < bars.size(); ++i) {
        if (bars[i].low <= ema20_15m * 1.002) hadLongPullback = true;
        if (bars[i].high >= ema20_15m * 0.998) hadShortPullback = true;
    }

    Signal signal;
    signal.symbol = tick.symbol;
    signal.confidence = 0.65;
    if (bullish && hadLongPullback && latest.close > priorHigh && latest.close > latest.open) {
        double stop = std::numeric_limits<double>::max();
        for (std::size_t i = bars.size() - 5; i < bars.size(); ++i)
            stop = std::min(stop, bars[i].low);
        if (stop <= 0.0 || stop >= latest.close) return std::nullopt;
        signal.action = SignalAction::BUY;
        signal.stopPrice = stop;
        signal.signalCandleOpenTimeMs = latest.openTimeMs;
        signal.reason = "4h_and_1h_uptrend;15m_pullback_then_10_bar_breakout";
        lastSignalCandleOpenTimeMs_ = latest.openTimeMs;
        return signal;
    }
    if (bearish && hadShortPullback && latest.close < priorLow && latest.close < latest.open) {
        double stop = 0.0;
        for (std::size_t i = bars.size() - 5; i < bars.size(); ++i)
            stop = std::max(stop, bars[i].high);
        if (stop <= latest.close) return std::nullopt;
        signal.action = SignalAction::SELL;
        signal.stopPrice = stop;
        signal.signalCandleOpenTimeMs = latest.openTimeMs;
        signal.reason = "4h_and_1h_downtrend;15m_pullback_then_10_bar_breakdown";
        lastSignalCandleOpenTimeMs_ = latest.openTimeMs;
        return signal;
    }
    return std::nullopt;
}
