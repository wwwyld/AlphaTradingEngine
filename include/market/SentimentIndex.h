#pragma once

#include "market/MarketSentiment.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace market {

// One UTC-daily observation. Features must be calculated only from candles
// closed by observedAtMs. The index is consumed on the following UTC day.
struct SentimentFactors {
    std::int64_t observedAtMs = 0;
    double momentum30d = 0.0;
    double momentum90d = 0.0;
    double drawdown30d = 0.0;       // positive fraction, e.g. 0.12 = 12% below high
    double downsideVol30d = 0.0;    // standard deviation of negative daily returns
    double takerBuyRatio = 0.5;     // [0,1]
    double fundingRate = 0.0;
};

struct SentimentIndexConfig {
    std::size_t minHistory = 90;
    std::size_t maxHistory = 365;
};

class SentimentIndex {
public:
    explicit SentimentIndex(SentimentIndexConfig config = {}) : config_(config) {}

    // Historical percentile rank in [0,100]. Ties receive the mid-rank.
    static double percentile(double value, const std::vector<double>& history) {
        if (!std::isfinite(value) || history.empty()) return 50.0;
        std::size_t less = 0, equal = 0, valid = 0;
        for (double x : history) {
            if (!std::isfinite(x)) continue;
            ++valid;
            if (x < value) ++less;
            else if (x == value) ++equal;
        }
        if (valid == 0) return 50.0;
        return 100.0 * (static_cast<double>(less) + 0.5 * equal) /
               static_cast<double>(valid);
    }

    MarketSentiment calculate(const std::vector<SentimentFactors>& observations,
                              std::size_t index) const {
        MarketSentiment unavailable;
        if (config_.minHistory == 0 || config_.maxHistory < config_.minHistory ||
            index >= observations.size()) return unavailable;
        const auto& current = observations[index];
        if (current.observedAtMs <= 0 || !valid(current)) return unavailable;
        if (index < config_.minHistory) return unavailable;

        const std::size_t begin = index > config_.maxHistory
            ? index - config_.maxHistory : 0;
        std::vector<double> momentum, drawdown, downsideVol, buyPressure, funding;
        for (std::size_t i = begin; i < index; ++i) {
            const auto& x = observations[i];
            if (x.observedAtMs <= 0 || !valid(x)) continue;
            momentum.push_back(0.5 * (x.momentum30d + x.momentum90d));
            drawdown.push_back(x.drawdown30d);
            downsideVol.push_back(x.downsideVol30d);
            buyPressure.push_back(x.takerBuyRatio);
            funding.push_back(x.fundingRate);
        }
        if (momentum.size() < config_.minHistory) return unavailable;

        const double m = percentile(0.5 * (current.momentum30d + current.momentum90d), momentum);
        const double d = 100.0 - percentile(current.drawdown30d, drawdown);
        const double v = 100.0 - percentile(current.downsideVol30d, downsideVol);
        const double b = percentile(current.takerBuyRatio, buyPressure);
        const double f = percentile(current.fundingRate, funding);
        const double value = 0.25*m + 0.25*d + 0.20*v + 0.15*b + 0.15*f;
        if (!std::isfinite(value)) return unavailable;
        return MarketSentiment{std::max(0.0, std::min(100.0, value)),
                               current.observedAtMs, true};
    }

private:
    static bool valid(const SentimentFactors& x) {
        return std::isfinite(x.momentum30d) && std::isfinite(x.momentum90d) &&
            std::isfinite(x.drawdown30d) && x.drawdown30d >= 0.0 &&
            std::isfinite(x.downsideVol30d) && x.downsideVol30d >= 0.0 &&
            std::isfinite(x.takerBuyRatio) && x.takerBuyRatio >= 0.0 &&
            x.takerBuyRatio <= 1.0 && std::isfinite(x.fundingRate);
    }
    SentimentIndexConfig config_;
};

} // namespace market
