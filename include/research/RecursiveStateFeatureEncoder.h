#pragma once

#include "market/Candle.h"
#include "research/AdaptiveMemoryTransitionModel.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace research {

struct RecursiveMarketFrame {
    std::int64_t decisionTimeMs = 0;
    RecursiveRegime state15m = RecursiveRegime::Unknown;
    RecursiveRegime state1h = RecursiveRegime::Unknown;
    RecursiveRegime state4h = RecursiveRegime::Unknown;
    RecursiveRegime state1d = RecursiveRegime::Unknown;
    std::vector<RecursiveRegime> history4h; // most recent first
    int volatilityBucket = 0;
    double atrPercent4h = 0.0;
    bool valid = false;
};

struct RecursiveFeatureEncoderConfig {
    std::size_t fastEmaPeriod = 20;
    std::size_t slowEmaPeriod = 50;
    std::size_t atrPeriod = 14;
    std::size_t historyDepth = 12;
};

class RecursiveStateFeatureEncoder {
public:
    explicit RecursiveStateFeatureEncoder(RecursiveFeatureEncoderConfig config = {});

    // Volatility quantile boundaries are fitted only from 4h bars that closed
    // no later than trainingCutoffTimeMs. Prepared indicators remain causal.
    bool fit(const market::KlineSeries& m15,
             const market::KlineSeries& h1,
             const market::KlineSeries& h4,
             const market::KlineSeries& d1,
             std::int64_t trainingCutoffTimeMs);

    RecursiveMarketFrame encode(std::int64_t decisionTimeMs) const;
    bool isFitted() const noexcept { return fitted_; }

private:
    struct PreparedBar {
        std::int64_t closeTimeMs = 0;
        RecursiveRegime state = RecursiveRegime::Unknown;
        double atrPercent = 0.0;
    };

    RecursiveFeatureEncoderConfig config_;
    std::vector<PreparedBar> m15_;
    std::vector<PreparedBar> h1_;
    std::vector<PreparedBar> h4_;
    std::vector<PreparedBar> d1_;
    double lowVolatilityCut_ = 0.0;
    double highVolatilityCut_ = 0.0;
    bool fitted_ = false;

    std::vector<PreparedBar> prepare(const market::KlineSeries& series) const;
    static const PreparedBar* latestAt(const std::vector<PreparedBar>& bars,
                                        std::int64_t decisionTimeMs);
};

} // namespace research
