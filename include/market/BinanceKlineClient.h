#pragma once

#include "market/Candle.h"
#include <cstddef>
#include <string>
#include <vector>

namespace market {

struct KlineFetchResult {
    bool ok = false;
    std::string error;
    KlineSeries series;
};

class BinanceKlineClient {
public:
    // Public market-data endpoint. No API key or trading permission is required.
    KlineFetchResult fetch(const std::string& symbol,
                           const std::string& interval,
                           std::size_t limit = 500) const;

    // Downloads a complete [startTimeMs, endTimeMs] range in Binance-sized pages.
    KlineFetchResult fetchHistorical(const std::string& symbol,
                                     const std::string& interval,
                                     std::int64_t startTimeMs,
                                     std::int64_t endTimeMs) const;

    // Exposed for deterministic unit tests using captured Binance responses.
    static bool parseResponse(const std::string& json,
                              const std::string& symbol,
                              const std::string& interval,
                              KlineSeries& output,
                              std::string& error);
};

} // namespace market
