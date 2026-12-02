#pragma once
#include "market/Candle.h"
#include <string>

namespace market {
struct KlineParseResult {
    KlineSeries series;
    std::string error;
    bool ok() const { return error.empty() && series.isValid(); }
};

class BinanceKlineParser {
public:
    // Parses Binance USD-M Futures /fapi/v1/klines array-of-arrays.
    // Incomplete final candles are excluded; malformed or non-contiguous data fails closed.
    static KlineParseResult parse(const std::string& json, const std::string& symbol,
                                  const std::string& interval, long long nowMs);
    static long long intervalMilliseconds(const std::string& interval);
};
}
