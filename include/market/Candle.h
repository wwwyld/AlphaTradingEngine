#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace market {

struct Candle {
    std::int64_t openTimeMs = 0;
    double open = 0.0;
    double high = 0.0;
    double low = 0.0;
    double close = 0.0;
    double volume = 0.0;
    std::int64_t closeTimeMs = 0;
    double quoteVolume = 0.0;
    std::int64_t tradeCount = 0;
    double takerBuyBaseVolume = 0.0;
    double takerBuyQuoteVolume = 0.0;

    bool isValid() const;
};

struct KlineSeries {
    std::string symbol;
    std::string interval;
    std::vector<Candle> candles;

    bool isValid() const;
    bool hasContinuousTimestamps() const;
};

} // namespace market
