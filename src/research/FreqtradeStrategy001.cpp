#include "research/FreqtradeStrategy001.h"
#include <cmath>
#include <limits>

namespace research {
namespace {
std::vector<double> ema(const std::vector<market::Candle>& bars, std::size_t period) {
    std::vector<double> out(bars.size(), std::numeric_limits<double>::quiet_NaN());
    if (period == 0 || bars.size() < period) return out;
    double seed = 0.0;
    for (std::size_t i = 0; i < period; ++i) seed += bars[i].close;
    out[period - 1] = seed / static_cast<double>(period);
    const double alpha = 2.0 / (static_cast<double>(period) + 1.0);
    for (std::size_t i = period; i < bars.size(); ++i)
        out[i] = alpha * bars[i].close + (1.0 - alpha) * out[i - 1];
    return out;
}
}

FreqtradeStrategy001::FreqtradeStrategy001(FreqtradeStrategy001Config config)
    : config_(config) {}

std::vector<FreqtradeStrategy001Signal> FreqtradeStrategy001::generate(
    const market::KlineSeries& series) const {
    std::vector<FreqtradeStrategy001Signal> signals(series.candles.size());
    if (!series.isValid() || series.interval != "5m" ||
        config_.fastEma == 0 || config_.midEma <= config_.fastEma ||
        config_.slowEma <= config_.midEma) return signals;

    const auto fast = ema(series.candles, config_.fastEma);
    const auto mid = ema(series.candles, config_.midEma);
    const auto slow = ema(series.candles, config_.slowEma);
    std::vector<double> haOpen(series.candles.size());
    std::vector<double> haClose(series.candles.size());

    for (std::size_t i = 0; i < series.candles.size(); ++i) {
        const auto& c = series.candles[i];
        haClose[i] = (c.open + c.high + c.low + c.close) / 4.0;
        haOpen[i] = i == 0 ? (c.open + c.close) / 2.0
                           : (haOpen[i - 1] + haClose[i - 1]) / 2.0;
        if (i == 0 || !std::isfinite(fast[i]) || !std::isfinite(mid[i]) ||
            !std::isfinite(slow[i]) || !std::isfinite(fast[i - 1]) ||
            !std::isfinite(mid[i - 1]) || !std::isfinite(slow[i - 1])) continue;

        auto& s = signals[i];
        s.enterLong = fast[i] > mid[i] && fast[i - 1] <= mid[i - 1] &&
                      haClose[i] > fast[i] && haOpen[i] < haClose[i];
        // Faithfully preserve upstream's unusual bullish EMA50/EMA100 cross.
        s.exitLong = mid[i] > slow[i] && mid[i - 1] <= slow[i - 1] &&
                     haClose[i] < fast[i] && haOpen[i] > haClose[i];
        s.ema20 = fast[i];
        s.ema50 = mid[i];
        s.ema100 = slow[i];
        s.haOpen = haOpen[i];
        s.haClose = haClose[i];
        s.valid = true;
    }
    return signals;
}

} // namespace research
