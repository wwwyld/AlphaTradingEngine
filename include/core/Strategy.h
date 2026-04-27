#pragma once
#include "core/MarketData.h"
#include "core/Signal.h"
#include <optional>

class Strategy {
public:
    virtual ~Strategy() = default;
    virtual std::optional<Signal> onMarketData(const MarketData& tick) = 0;
};
