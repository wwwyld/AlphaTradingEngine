#pragma once

#include "market/Candle.h"
#include <cstddef>
#include <vector>

namespace research {

struct FreqtradeStrategy001Config {
    std::size_t fastEma = 20;
    std::size_t midEma = 50;
    std::size_t slowEma = 100;
};

struct FreqtradeStrategy001Signal {
    bool enterLong = false;
    bool exitLong = false;
    double ema20 = 0.0;
    double ema50 = 0.0;
    double ema100 = 0.0;
    double haOpen = 0.0;
    double haClose = 0.0;
    bool valid = false;
};

// Faithful signal-layer port of the public Freqtrade Strategy001.
// ROI, stoploss, order-fill and portfolio simulation belong to the runner.
class FreqtradeStrategy001 {
public:
    explicit FreqtradeStrategy001(FreqtradeStrategy001Config config = {});
    std::vector<FreqtradeStrategy001Signal> generate(
        const market::KlineSeries& fiveMinuteBars) const;
private:
    FreqtradeStrategy001Config config_;
};

} // namespace research
