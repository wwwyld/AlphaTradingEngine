#pragma once
#include "market/Candle.h"
#include "market/MarketRegime.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace market {

struct RegimeFeatures {
    double emaFast = 0.0;
    double emaSlow = 0.0;
    double emaLong = 0.0;
    double emaLongSlope = 0.0;
    double emaSpread = 0.0;
    double emaLongSlopeAtr = 0.0;
    double emaSpreadAtr = 0.0;
    double adxProxy = 0.0;
    double atrPercent = 0.0;
    double rangeEfficiency = 0.0;
    double rangeWidthAtr = 0.0;
    double directionalFlipRatio = 0.0;
    double atrSwingReversals = 0.0;
    double structureDirection = 0.0;
    bool valid = false;
};

struct RegimeFeatureCache {
    std::vector<double> emaFast;
    std::vector<double> emaSlow;
    std::vector<double> emaLong;
    std::vector<double> emaLongSlope;

    bool matches(std::size_t size) const {
        return emaFast.size() == size && emaSlow.size() == size &&
               emaLong.size() == size && emaLongSlope.size() == size;
    }
};

struct RegimeClassifierConfig {
    std::size_t fastPeriod = 20;
    std::size_t slowPeriod = 50;
    std::size_t longPeriod = 200;
    std::size_t atrPeriod = 14;
    std::size_t structureLookback = 20;
    double trendSlopeThreshold = 0.001;
    double trendSeparationThreshold = 0.001;
    double rangeEfficiencyMax = 0.25;
};

class RegimeClassifier {
public:
    explicit RegimeClassifier(RegimeClassifierConfig config = {}) : config_(config) {}

    RegimeFeatures extract(const KlineSeries& series) const {
        if (!series.isValid()) return {};
        return extractAt(series, series.candles.size() - 1);
    }

    // Precompute recursive EMA series once. Replaying many timestamps then
    // becomes O(1) for EMA lookups instead of rescanning all prior candles.
    RegimeFeatureCache prepare(const KlineSeries& series) const {
        RegimeFeatureCache cache;
        if (!series.isValid() || config_.fastPeriod == 0 ||
            config_.slowPeriod <= config_.fastPeriod ||
            config_.longPeriod <= config_.slowPeriod) return cache;
        const std::size_t n = series.candles.size();
        cache.emaFast.resize(n);
        cache.emaSlow.resize(n);
        cache.emaLong.resize(n);
        cache.emaLongSlope.resize(n);
        const double af = 2.0 / (static_cast<double>(config_.fastPeriod) + 1.0);
        const double as = 2.0 / (static_cast<double>(config_.slowPeriod) + 1.0);
        const double al = 2.0 / (static_cast<double>(config_.longPeriod) + 1.0);
        cache.emaFast[0] = cache.emaSlow[0] = cache.emaLong[0] = series.candles[0].close;
        for (std::size_t i = 1; i < n; ++i) {
            const double close = series.candles[i].close;
            cache.emaFast[i] = af * close + (1.0 - af) * cache.emaFast[i - 1];
            cache.emaSlow[i] = as * close + (1.0 - as) * cache.emaSlow[i - 1];
            cache.emaLong[i] = al * close + (1.0 - al) * cache.emaLong[i - 1];
        }
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t oldIndex = i > 10 ? i - 10 : 0;
            cache.emaLongSlope[i] = cache.emaLong[oldIndex] > 0.0
                ? cache.emaLong[i] / cache.emaLong[oldIndex] - 1.0 : 0.0;
        }
        return cache;
    }

    // Read a closed-candle prefix without constructing/copying a temporary
    // KlineSeries. Supply a prepared cache for O(1) EMA lookup during replay.
    RegimeFeatures extractAt(const KlineSeries& series, std::size_t last,
                             const RegimeFeatureCache* cache = nullptr) const {
        RegimeFeatures f;
        if (config_.fastPeriod == 0 ||
            config_.slowPeriod <= config_.fastPeriod ||
            config_.longPeriod <= config_.slowPeriod ||
            config_.atrPeriod == 0 || config_.structureLookback < 2 ||
            last >= series.candles.size() ||
            last + 1 < config_.longPeriod + config_.atrPeriod + 2)
            return f;

        if (cache && cache->matches(series.candles.size())) {
            f.emaFast = cache->emaFast[last];
            f.emaSlow = cache->emaSlow[last];
            f.emaLong = cache->emaLong[last];
            f.emaLongSlope = cache->emaLongSlope[last];
        } else {
            const auto emaAt = [&](std::size_t period, std::size_t end) {
                const double alpha = 2.0 / (static_cast<double>(period) + 1.0);
                double value = series.candles[0].close;
                for (std::size_t i = 1; i <= end; ++i)
                    value = alpha * series.candles[i].close + (1.0 - alpha) * value;
                return value;
            };
            f.emaFast = emaAt(config_.fastPeriod, last);
            f.emaSlow = emaAt(config_.slowPeriod, last);
            f.emaLong = emaAt(config_.longPeriod, last);
            const std::size_t slopeStart = last > 10 ? last - 10 : 0;
            const double oldLong = emaAt(config_.longPeriod, slopeStart);
            f.emaLongSlope = oldLong > 0.0 ? (f.emaLong / oldLong - 1.0) : 0.0;
        }
        f.emaSpread = f.emaSlow > 0.0 ? (f.emaFast - f.emaSlow) / f.emaSlow : 0.0;

        double trSum = 0.0, directional = 0.0;
        const std::size_t start = last + 1 > config_.atrPeriod ? last + 1 - config_.atrPeriod : 1;
        for (std::size_t i = start; i <= last; ++i) {
            const auto& c = series.candles[i];
            const auto& prev = series.candles[i - 1];
            const double tr = std::max({c.high - c.low, std::abs(c.high - prev.close),
                                        std::abs(c.low - prev.close)});
            trSum += tr;
            directional += std::abs(c.close - prev.close);
        }
        const double atr = trSum / static_cast<double>(config_.atrPeriod);
        f.atrPercent = atr / series.candles[last].close;
        // Diagnostic volatility normalization only. Long EMA slope spans the
        // same 10-bar interval used by emaLongSlope; sqrt(10) is a first-pass
        // diffusion scale. EMA spread is normalized by one-bar ATR%.
        const double atrScale = f.atrPercent;
        f.emaLongSlopeAtr = atrScale > 0.0
            ? f.emaLongSlope / (atrScale * std::sqrt(10.0)) : 0.0;
        f.emaSpreadAtr = atrScale > 0.0 ? f.emaSpread / atrScale : 0.0;
        f.adxProxy = trSum > 0.0 ? std::min(1.0, directional / trSum) : 0.0;

        const std::size_t lookbackStart = last + 1 > config_.structureLookback
            ? last + 1 - config_.structureLookback : 0;
        double highest = series.candles[lookbackStart].high;
        double lowest = series.candles[lookbackStart].low;
        for (std::size_t i = lookbackStart + 1; i <= last; ++i) {
            highest = std::max(highest, series.candles[i].high);
            lowest = std::min(lowest, series.candles[i].low);
        }
        const double netMove = std::abs(series.candles[last].close -
                                        series.candles[lookbackStart].close);
        double path = 0.0;
        for (std::size_t i = lookbackStart + 1; i <= last; ++i)
            path += std::abs(series.candles[i].close - series.candles[i - 1].close);
        f.rangeEfficiency = path > 0.0 ? netMove / path : 0.0;
        f.rangeWidthAtr = atr > 0.0 ? (highest - lowest) / atr : 0.0;
        int previousDirection = 0;
        std::size_t directionObservations = 0;
        std::size_t directionFlips = 0;
        for (std::size_t i = lookbackStart + 1; i <= last; ++i) {
            const double change = series.candles[i].close - series.candles[i - 1].close;
            const int direction = change > 0.0 ? 1 : (change < 0.0 ? -1 : 0);
            if (direction == 0) continue;
            if (previousDirection != 0) {
                ++directionObservations;
                if (direction != previousDirection) ++directionFlips;
            }
            previousDirection = direction;
        }
        f.directionalFlipRatio = directionObservations > 0
            ? static_cast<double>(directionFlips) / static_cast<double>(directionObservations)
            : 0.0;
        // Count confirmed reversals only after price moves at least 0.5 ATR
        // from the running extreme. This filters sub-ATR close-to-close noise.
        const double swingThreshold = 0.5 * atr;
        int swingDirection = 0;
        double swingExtreme = series.candles[lookbackStart].close;
        std::size_t swingReversals = 0;
        if (swingThreshold > 0.0) {
            for (std::size_t i = lookbackStart + 1; i <= last; ++i) {
                const double close = series.candles[i].close;
                if (swingDirection == 0) {
                    if (close - swingExtreme >= swingThreshold) {
                        swingDirection = 1;
                        swingExtreme = close;
                    } else if (swingExtreme - close >= swingThreshold) {
                        swingDirection = -1;
                        swingExtreme = close;
                    }
                } else if (swingDirection > 0) {
                    swingExtreme = std::max(swingExtreme, close);
                    if (swingExtreme - close >= swingThreshold) {
                        ++swingReversals;
                        swingDirection = -1;
                        swingExtreme = close;
                    }
                } else {
                    swingExtreme = std::min(swingExtreme, close);
                    if (close - swingExtreme >= swingThreshold) {
                        ++swingReversals;
                        swingDirection = 1;
                        swingExtreme = close;
                    }
                }
            }
        }
        f.atrSwingReversals = static_cast<double>(swingReversals);
        f.structureDirection = series.candles[last].close >=
            series.candles[lookbackStart].close ? 1.0 : -1.0;
        f.valid = std::isfinite(f.atrPercent) && std::isfinite(f.emaLongSlope) &&
                  std::isfinite(f.emaLongSlopeAtr) && std::isfinite(f.emaSpreadAtr) &&
                  std::isfinite(f.rangeWidthAtr) &&
                  std::isfinite(f.directionalFlipRatio) &&
                  std::isfinite(f.atrSwingReversals) && highest >= lowest;
        return f;
    }

    RegimeScores score(const KlineSeries& h1, const KlineSeries& h4) const {
        if (!h1.isValid() || !h4.isValid()) return {};
        return scoreAt(h1, h1.candles.size() - 1, h4, h4.candles.size() - 1);
    }

    RegimeScores scoreAt(const KlineSeries& h1, std::size_t h1Last,
                         const KlineSeries& h4, std::size_t h4Last,
                         const RegimeFeatureCache* h1Cache = nullptr,
                         const RegimeFeatureCache* h4Cache = nullptr) const {
        auto primary = score(extractAt(h1, h1Last, h1Cache));
        const auto context = score(extractAt(h4, h4Last, h4Cache));
        const Regime broad = context.strongest();
        const Regime local = primary.strongest();
        if ((broad == Regime::Uptrend && local == Regime::Downtrend) ||
            (broad == Regime::Downtrend && local == Regime::Uptrend)) {
            const std::size_t directionalIndex = local == Regime::Uptrend ? 0 : 1;
            primary.values[directionalIndex] *= 0.70;
        }
        return primary;
    }

    RegimeScores score(const RegimeFeatures& f) const {
        RegimeScores s;
        if (!f.valid || !std::isfinite(config_.trendSlopeThreshold) ||
            config_.trendSlopeThreshold <= 0.0 ||
            !std::isfinite(config_.trendSeparationThreshold) ||
            config_.trendSeparationThreshold <= 0.0 ||
            !std::isfinite(config_.rangeEfficiencyMax) ||
            config_.rangeEfficiencyMax <= 0.0 ||
            !std::isfinite(f.emaFast) || !std::isfinite(f.emaSlow) ||
            !std::isfinite(f.emaLongSlope) ||
            !std::isfinite(f.rangeEfficiency) ||
            !std::isfinite(f.structureDirection) ||
            f.emaSlow <= 0.0 || f.rangeEfficiency < 0.0) return s;

        const double emaSpread = (f.emaFast - f.emaSlow) / f.emaSlow;
        const double positiveSlope = clamp01(
            std::max(0.0, f.emaLongSlope) / config_.trendSlopeThreshold);
        const double negativeSlope = clamp01(
            std::max(0.0, -f.emaLongSlope) / config_.trendSlopeThreshold);
        const double positiveSpread = clamp01(
            std::max(0.0, emaSpread) / config_.trendSeparationThreshold);
        const double negativeSpread = clamp01(
            std::max(0.0, -emaSpread) / config_.trendSeparationThreshold);
        const double efficiency = clamp01(
            f.rangeEfficiency / config_.rangeEfficiencyMax);

        const double up = clamp01(0.5 * positiveSlope + 0.5 * positiveSpread +
            0.20 * std::max(0.0, f.structureDirection) * f.rangeEfficiency);
        const double down = clamp01(0.5 * negativeSlope + 0.5 * negativeSpread +
            0.20 * std::max(0.0, -f.structureDirection) * f.rangeEfficiency);
        const double directionalStrength = std::max(up, down);
        const double range = clamp01(1.0 - directionalStrength - 0.35 * efficiency);
        s.values[0] = up;
        s.values[1] = down;
        s.values[2] = range;
        return s;
    }

private:
    static double clamp01(double x) { return std::max(0.0, std::min(1.0, x)); }
    RegimeClassifierConfig config_;
};

} // namespace market
