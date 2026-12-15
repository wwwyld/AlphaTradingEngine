#pragma once
#include <cmath>
#include <cstdint>

namespace market {

enum class SentimentBand { ExtremeFear, Fear, Neutral, Greed, ExtremeGreed, Unavailable };

struct MarketSentiment {
    double value = 50.0;
    std::int64_t observedAtMs = 0;
    bool available = false;
};

struct SentimentAssessment {
    SentimentBand band = SentimentBand::Unavailable;
    double riskMultiplier = 1.0;
    bool valid = false;
};

inline SentimentAssessment assessSentiment(const MarketSentiment& input,
                                           std::int64_t nowMs,
                                           std::int64_t maxAgeMs = 36LL * 60 * 60 * 1000) {
    SentimentAssessment out;
    if (!input.available || !std::isfinite(input.value) ||
        input.value < 0.0 || input.value > 100.0 ||
        input.observedAtMs <= 0 || nowMs < input.observedAtMs ||
        nowMs - input.observedAtMs > maxAgeMs) return out;
    out.valid = true;
    if (input.value < 20.0) { out.band = SentimentBand::ExtremeFear; out.riskMultiplier = 0.65; }
    else if (input.value < 40.0) { out.band = SentimentBand::Fear; out.riskMultiplier = 0.85; }
    else if (input.value < 60.0) { out.band = SentimentBand::Neutral; out.riskMultiplier = 1.0; }
    else if (input.value < 80.0) { out.band = SentimentBand::Greed; out.riskMultiplier = 0.90; }
    else { out.band = SentimentBand::ExtremeGreed; out.riskMultiplier = 0.65; }
    return out;
}

} // namespace market
