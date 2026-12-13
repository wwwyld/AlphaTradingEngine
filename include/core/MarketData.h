#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Candle {
    std::int64_t openTimeMs = 0;
    double open = 0.0;
    double high = 0.0;
    double low = 0.0;
    double close = 0.0;
    double volume = 0.0;
    std::int64_t closeTimeMs = 0;
};

struct MarketData {
    std::string symbol;
    double markPrice = 0.0;
    double fundingRate = 0.0;
    std::string timestamp;
    std::vector<Candle> candles15m;
    std::vector<Candle> candles1h;
    std::vector<Candle> candles4h;
    std::int64_t nextFundingTimeMs = 0;
};
