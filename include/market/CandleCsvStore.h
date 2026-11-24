#pragma once

#include "market/Candle.h"
#include <string>

namespace market {

class CandleCsvStore {
public:
    // Replaces the target file with a complete, validated series.
    static bool save(const std::string& path, const KlineSeries& series, std::string& error);
    static bool load(const std::string& path,
                     const std::string& symbol,
                     const std::string& interval,
                     KlineSeries& output,
                     std::string& error);
};

} // namespace market
