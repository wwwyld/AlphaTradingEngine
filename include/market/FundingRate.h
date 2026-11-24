#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace market {
struct FundingRate {
    std::int64_t fundingTimeMs = 0;
    double fundingRate = 0.0;
    double markPrice = 0.0;
    bool isValid() const;
};
struct FundingRateSeries {
    std::string symbol;
    std::vector<FundingRate> rates;
    bool isValid() const;
};
}
