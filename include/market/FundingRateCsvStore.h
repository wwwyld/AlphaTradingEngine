#pragma once
#include "market/FundingRate.h"
#include <string>
namespace market {
class FundingRateCsvStore {
public:
    static bool save(const std::string& path, const FundingRateSeries& series, std::string& error);
    static bool load(const std::string& path, const std::string& symbol,
                     FundingRateSeries& output, std::string& error);
};
}
