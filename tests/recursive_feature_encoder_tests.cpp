#include "research/RecursiveStateFeatureEncoder.h"

#include <iostream>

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
            c.open = close - 0.05; c.high = close + 1.0;
            c.low = close - 1.0; c.close = close; c.volume = 10.0;
            s.candles.push_back(c);
        }
    };
    fill(m15, 7680, 15LL * 60LL * 1000LL);
    fill(h1, 1920, 60LL * 60LL * 1000LL);
    fill(h4, 480, 4LL * 60LL * 60LL * 1000LL);
    fill(d1, 100, 24LL * 60LL * 60LL * 1000LL);

    research::RecursiveStateFeatureEncoder encoder;
    const auto cutoff = h4.candles[300].closeTimeMs;
    if (!encoder.fit(m15, h1, h4, d1, cutoff)) return 1;
    const auto frame = encoder.encode(h4.candles[400].closeTimeMs);
    if (!frame.valid || frame.history4h.size() != 12) return 2;
    if (frame.state4h != research::RecursiveRegime::Up ||
        frame.state1d != research::RecursiveRegime::Up) return 3;

    // A decision before the first fully formed daily state must not fabricate
    // a value from future bars.
    const auto early = encoder.encode(d1.candles[10].closeTimeMs);
    if (early.valid) return 4;

    std::cout << "recursive feature encoder tests passed\n";
    return 0;
}
