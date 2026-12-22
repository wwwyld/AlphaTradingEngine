#include "research/FreqtradeStrategy001.h"
#include <cassert>
#include <iostream>

int main() {
    market::KlineSeries invalid;
    invalid.symbol = "BTCUSDT";
    invalid.interval = "1m";
    invalid.candles.push_back({0, 59999, 100, 101, 99, 100, 1});
    assert(research::FreqtradeStrategy001{}.generate(invalid).size() == 1);

    market::KlineSeries tooShort;
    tooShort.symbol = "BTCUSDT";
    tooShort.interval = "5m";
    for (int i = 0; i < 80; ++i) {
        const double p = 100.0 + i * 0.1;
        tooShort.candles.push_back({i * 300000LL, i * 300000LL + 299999,
                                    p, p + 1, p - 1, p, 1});
    }
    const auto signals = research::FreqtradeStrategy001{}.generate(tooShort);
    assert(signals.size() == tooShort.candles.size());
    for (const auto& s : signals) assert(!s.valid);

    market::KlineSeries enough;
    enough.symbol = "BTCUSDT";
    enough.interval = "5m";
    for (int i = 0; i < 180; ++i) {
        const double p = 100.0 + 0.03 * i + 2.0 * (i > 90 ? 1.0 : 0.0);
        enough.candles.push_back({i * 300000LL, i * 300000LL + 299999,
                                  p, p + 0.5, p - 0.5, p, 10});
    }
    const auto ready = research::FreqtradeStrategy001{}.generate(enough);
    assert(ready.size() == enough.candles.size());
    bool anyValid = false;
    for (const auto& s : ready) anyValid = anyValid || s.valid;
    assert(anyValid);
    std::cout << "[PASS] Strategy001 signal generation smoke tests\n";
    return 0;
}
