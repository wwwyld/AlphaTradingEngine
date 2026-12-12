#pragma once
#include "core/MarketData.h"
#include "core/Signal.h"
#include <optional>
#include <string>

class Strategy {
public:
    virtual ~Strategy() = default;
    virtual std::optional<Signal> onMarketData(const MarketData& tick) = 0;
    virtual std::string strategyId() const { return "unknown"; }
    virtual std::string strategyVersion() const { return "unversioned"; }
};
