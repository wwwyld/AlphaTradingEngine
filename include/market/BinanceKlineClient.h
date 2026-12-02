#pragma once
#include "market/BinanceKlineParser.h"
#include <string>

namespace market {
class BinanceKlineClient {
public:
    KlineParseResult fetch(const std::string& symbol,const std::string& interval,
                           int limit,long long nowMs) const;
};
}
