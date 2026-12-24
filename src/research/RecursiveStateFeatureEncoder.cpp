#include "research/RecursiveStateFeatureEncoder.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace research {
namespace {
std::vector<double> calculateEma(const std::vector<market::Candle>& candles,
                                 std::size_t period) {
    std::vector<double> out(candles.size(), std::numeric_limits<double>::quiet_NaN());
    if (period == 0 || candles.size() < period) return out;
    const double alpha = 2.0 / (static_cast<double>(period) + 1.0);
    double seed = 0.0;
    for (std::size_t i = 0; i < period; ++i) seed += candles[i].close;
    out[period - 1] = seed / static_cast<double>(period);
    for (std::size_t i = period; i < candles.size(); ++i)
        out[i] = alpha * candles[i].close + (1.0 - alpha) * out[i - 1];
    return out;
}

std::vector<double> calculateAtr(const std::vector<market::Candle>& candles,
                                 std::size_t period) {
    std::vector<double> out(candles.size(), std::numeric_limits<double>::quiet_NaN());
    if (period == 0 || candles.size() <= period) return out;
    std::vector<double> tr(candles.size(), 0.0);
    for (std::size_t i = 1; i < candles.size(); ++i) {
        tr[i] = std::max({candles[i].high - candles[i].low,
                          std::abs(candles[i].high - candles[i - 1].close),
                          std::abs(candles[i].low - candles[i - 1].close)});
    }
    double seed = 0.0;
    for (std::size_t i = 1; i <= period; ++i) seed += tr[i];
    out[period] = seed / static_cast<double>(period);
    for (std::size_t i = period + 1; i < candles.size(); ++i)
        out[i] = (out[i - 1] * static_cast<double>(period - 1) + tr[i]) /
                 static_cast<double>(period);
    return out;
}

double quantile(std::vector<double> values, double q) {
    if (values.empty()) return 0.0;
    std::sort(values.begin(), values.end());
    const double pos = q * static_cast<double>(values.size() - 1);
    const auto lo = static_cast<std::size_t>(std::floor(pos));
    const auto hi = static_cast<std::size_t>(std::ceil(pos));
    const double weight = pos - static_cast<double>(lo);
    return values[lo] * (1.0 - weight) + values[hi] * weight;
}
}

RecursiveStateFeatureEncoder::RecursiveStateFeatureEncoder(
    RecursiveFeatureEncoderConfig config) : config_(config) {}

std::vector<RecursiveStateFeatureEncoder::PreparedBar>
RecursiveStateFeatureEncoder::prepare(const market::KlineSeries& series) const {
    std::vector<PreparedBar> result(series.candles.size());
    const auto fast = calculateEma(series.candles, config_.fastEmaPeriod);
    const auto slow = calculateEma(series.candles, config_.slowEmaPeriod);
    const auto atr = calculateAtr(series.candles, config_.atrPeriod);
    for (std::size_t i = 0; i < series.candles.size(); ++i) {
        const auto& candle = series.candles[i];
        result[i].closeTimeMs = candle.closeTimeMs;
        if (!std::isfinite(fast[i]) || !std::isfinite(slow[i]) ||
            !std::isfinite(atr[i]) || candle.close <= 0.0) continue;
        if (candle.close > slow[i] && fast[i] > slow[i])
            result[i].state = RecursiveRegime::Up;
        else if (candle.close < slow[i] && fast[i] < slow[i])
            result[i].state = RecursiveRegime::Down;
        else
            result[i].state = RecursiveRegime::Range;
        result[i].atrPercent = atr[i] / candle.close;
    }
    return result;
}

bool RecursiveStateFeatureEncoder::fit(
    const market::KlineSeries& m15, const market::KlineSeries& h1,
    const market::KlineSeries& h4, const market::KlineSeries& d1,
    std::int64_t trainingCutoffTimeMs) {
    fitted_ = false;
    m15_.clear(); h1_.clear(); h4_.clear(); d1_.clear();
    if (trainingCutoffTimeMs < 0 || config_.fastEmaPeriod == 0 ||
        config_.slowEmaPeriod <= config_.fastEmaPeriod ||
        config_.atrPeriod == 0 || config_.historyDepth == 0 ||
        !m15.isValid() || !h1.isValid() || !h4.isValid() || !d1.isValid() ||
        m15.interval != "15m" || h1.interval != "1h" ||
        h4.interval != "4h" || d1.interval != "1d" ||
        m15.symbol != h1.symbol || m15.symbol != h4.symbol ||
        m15.symbol != d1.symbol) return false;

    m15_ = prepare(m15);
    h1_ = prepare(h1);
    h4_ = prepare(h4);
    d1_ = prepare(d1);

    std::vector<double> trainingAtr;
    for (const auto& bar : h4_) {
        if (bar.closeTimeMs <= trainingCutoffTimeMs &&
            bar.state != RecursiveRegime::Unknown &&
            std::isfinite(bar.atrPercent) && bar.atrPercent > 0.0)
            trainingAtr.push_back(bar.atrPercent);
    }
    if (trainingAtr.size() < 30) {
        m15_.clear(); h1_.clear(); h4_.clear(); d1_.clear();
        return false;
    }
    lowVolatilityCut_ = quantile(trainingAtr, 1.0 / 3.0);
    highVolatilityCut_ = quantile(trainingAtr, 2.0 / 3.0);
    fitted_ = true;
    return true;
}

const RecursiveStateFeatureEncoder::PreparedBar*
RecursiveStateFeatureEncoder::latestAt(const std::vector<PreparedBar>& bars,
                                       std::int64_t decisionTimeMs) {
    const auto it = std::upper_bound(
        bars.begin(), bars.end(), decisionTimeMs,
        [](std::int64_t t, const PreparedBar& bar) { return t < bar.closeTimeMs; });
    if (it == bars.begin()) return nullptr;
    return &*(it - 1);
}

RecursiveMarketFrame RecursiveStateFeatureEncoder::encode(
    std::int64_t decisionTimeMs) const {
    RecursiveMarketFrame frame;
    frame.decisionTimeMs = decisionTimeMs;
    if (!fitted_ || decisionTimeMs < 0) return frame;
    const auto* m15 = latestAt(m15_, decisionTimeMs);
    const auto* h1 = latestAt(h1_, decisionTimeMs);
    const auto* h4 = latestAt(h4_, decisionTimeMs);
    const auto* d1 = latestAt(d1_, decisionTimeMs);
    if (!m15 || !h1 || !h4 || !d1 ||
        m15->state == RecursiveRegime::Unknown ||
        h1->state == RecursiveRegime::Unknown ||
        h4->state == RecursiveRegime::Unknown ||
        d1->state == RecursiveRegime::Unknown) return frame;

    frame.state15m = m15->state;
    frame.state1h = h1->state;
    frame.state4h = h4->state;
    frame.state1d = d1->state;
    frame.atrPercent4h = h4->atrPercent;
    frame.volatilityBucket = h4->atrPercent <= lowVolatilityCut_ ? 0 :
        (h4->atrPercent <= highVolatilityCut_ ? 1 : 2);

    auto it = std::upper_bound(
        h4_.begin(), h4_.end(), decisionTimeMs,
        [](std::int64_t t, const PreparedBar& bar) { return t < bar.closeTimeMs; });
    while (it != h4_.begin() && frame.history4h.size() < config_.historyDepth) {
        --it;
        if (it->state == RecursiveRegime::Unknown) return RecursiveMarketFrame{};
        frame.history4h.push_back(it->state);
    }
    if (frame.history4h.size() != config_.historyDepth) return RecursiveMarketFrame{};
    frame.valid = true;
    return frame;
}

} // namespace research
