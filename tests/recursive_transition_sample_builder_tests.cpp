#include "research/RecursiveTransitionSampleBuilder.h"

#include <iostream>
#include <string>
#include <vector>

int main() {
    market::KlineSeries m15, h1, h4, d1;
    m15.symbol = h1.symbol = h4.symbol = d1.symbol = "BTCUSDT";
    m15.interval = "15m"; h1.interval = "1h"; h4.interval = "4h"; d1.interval = "1d";
    auto fill = [](market::KlineSeries& s, std::size_t n, std::int64_t step) {
        for (std::size_t i = 0; i < n; ++i) {
            const double close = 100.0 + static_cast<double>(i) * 0.1;
            market::Candle c;
            c.openTimeMs = static_cast<std::int64_t>(i) * step;
            c.closeTimeMs = c.openTimeMs + step - 1;
            c.open = close - 0.05;
            c.high = close + 1.0;
            c.low = close - 1.0;
            c.close = close;
            c.volume = 10.0;
            s.candles.push_back(c);
        }
    };
    fill(m15, 7680, 15LL * 60LL * 1000LL);
    fill(h1, 1920, 60LL * 60LL * 1000LL);
    fill(h4, 480, 4LL * 60LL * 60LL * 1000LL);
    fill(d1, 100, 24LL * 60LL * 60LL * 1000LL);

    research::RecursiveStateFeatureEncoder encoder;
    const auto cutoff = h4.candles[420].closeTimeMs;
    if (!encoder.fit(m15, h1, h4, d1, cutoff)) return 1;

    std::vector<research::TransitionSample> samples;
    std::string error;
    if (!research::RecursiveTransitionSampleBuilder::build(
            h4, encoder, cutoff, samples, &error)) {
        std::cerr << error << "\n";
        return 2;
    }
    if (samples.size() < 42) return 3;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        if (samples[i].labelAvailableAtMs > cutoff ||
            samples[i].labelAvailableAtMs < samples[i].decisionTimeMs ||
            (i && samples[i].decisionTimeMs <= samples[i - 1].decisionTimeMs))
            return 4;
    }
    if (samples.back().labelAvailableAtMs > cutoff) return 5;

    research::AdaptiveMemoryTransitionModel model;
    if (!model.fit(samples, cutoff) || !model.isFitted()) return 6;

    // A cutoff before any D1-ready labels must not silently fabricate samples.
    if (research::RecursiveTransitionSampleBuilder::build(
            h4, encoder, h4.candles[100].closeTimeMs, samples, &error))
        return 7;

    auto gappedH4 = h4;
    gappedH4.candles.erase(gappedH4.candles.begin() + 200);
    if (research::RecursiveTransitionSampleBuilder::build(
            gappedH4, encoder, cutoff, samples, &error))
        return 8;
    if (error != "four_hour_series_has_gap_or_timestamp_misalignment")
        return 9;

    std::cout << "recursive transition sample builder tests passed\n";
    return 0;
}
