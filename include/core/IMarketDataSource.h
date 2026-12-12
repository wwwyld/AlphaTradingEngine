#pragma once
#include "core/MarketData.h"
#include <optional>
#include <string>
class IMarketDataSource {
public:
 virtual ~IMarketDataSource() = default;
 virtual bool start() = 0;
 virtual std::optional<MarketData> next() = 0;
 virtual std::string lastError() const = 0;
 virtual std::string sourceName() const { return "UNKNOWN"; }
};
