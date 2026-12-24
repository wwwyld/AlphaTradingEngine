#pragma once

#include "market/Candle.h"
#include "research/AdaptiveMemoryTransitionModel.h"
#include "research/RecursiveStateFeatureEncoder.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace research {

// Creates one-step-ahead 4h regime labels. A sample is admitted only when
// the next 4h candle has closed by the explicit training cutoff.
class RecursiveTransitionSampleBuilder {
public:
    static constexpr std::int64_t FourHoursMs = 4LL * 60LL * 60LL * 1000LL;
    static bool build(const market::KlineSeries& h4,
                      const RecursiveStateFeatureEncoder& encoder,
                      std::int64_t trainingCutoffTimeMs,
                      std::vector<TransitionSample>& samples,
                      std::string* error = nullptr) {
        const auto fail = [&](const char* message) {
            if (error) *error = message;
            samples.clear();
            return false;
        };
        samples.clear();
        if (!encoder.isFitted() || !h4.isValid() || h4.interval != "4h" ||
            trainingCutoffTimeMs < 0)
            return fail("invalid_transition_sample_builder_input");

        for (std::size_t i = 0; i < h4.candles.size(); ++i) {
            const auto& candle = h4.candles[i];
            if (candle.closeTimeMs != candle.openTimeMs + FourHoursMs - 1 ||
                (i > 0 && candle.openTimeMs !=
                    h4.candles[i - 1].openTimeMs + FourHoursMs))
                return fail("four_hour_series_has_gap_or_timestamp_misalignment");
        }

        for (std::size_t i = 0; i + 1 < h4.candles.size(); ++i) {
            const auto decisionTime = h4.candles[i].closeTimeMs;
            const auto labelAvailableAt = h4.candles[i + 1].closeTimeMs;
            if (labelAvailableAt > trainingCutoffTimeMs) break;

            const auto current = encoder.encode(decisionTime);
            const auto next = encoder.encode(labelAvailableAt);
            if (!current.valid || !next.valid) continue;

            TransitionSample sample;
            sample.decisionTimeMs = decisionTime;
            sample.labelAvailableAtMs = labelAvailableAt;
            sample.history = current.history4h;
            sample.slowState = current.state1d;
            sample.volatilityBucket = current.volatilityBucket;
            sample.nextState = next.state4h;
            if (!samples.empty() &&
                (sample.decisionTimeMs <= samples.back().decisionTimeMs ||
                 sample.labelAvailableAtMs < samples.back().labelAvailableAtMs))
                return fail("transition_samples_not_chronological");
            samples.push_back(std::move(sample));
        }

        if (samples.empty())
            return fail("no_mature_transition_labels_before_training_cutoff");
        if (error) error->clear();
        return true;
    }
};

} // namespace research
