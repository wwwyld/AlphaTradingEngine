#pragma once
#include "market/FundingRate.h"
#include <cstdint>
#include <string>

namespace market {
struct FundingRateFetchResult {
    bool ok = false;
    std::string error;
    FundingRateSeries series;
};
class BinanceFundingRateClient {
public:
    FundingRateFetchResult fetchHistorical(const std::string& symbol,
                                           std::int64_t startTimeMs,
                                           std::int64_t endTimeMs) const;
    static bool parseResponse(const std::string& json,
                              const std::string& symbol,
                              FundingRateSeries& output,
                              std::string& error);
};
}
