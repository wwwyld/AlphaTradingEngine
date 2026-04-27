#pragma once
#include <string>

struct MarketData {
    std::string symbol;
    double markPrice = 0.0;
    double fundingRate = 0.0;
    std::string timestamp;
};
