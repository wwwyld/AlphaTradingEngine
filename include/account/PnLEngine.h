#pragma once

#include "FillEvent.h"
#include "PositionManager.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace account {

class PnLEngine
{
public:
    // Must be called before PositionManager::onFill so the pre-fill position
    // and its average entry price are still available.
    void onFill(const FillEvent& fill, const PositionManager& positions)
    {
        if (std::isfinite(fill.fee) && fill.fee >= 0.0) totalFees += fill.fee;
        const Position* position = positions.get(fill.symbol);
        if (position == nullptr || position->quantity == 0.0) return;

        const bool closesLong = position->quantity > 0.0 && !fill.isBuy;
        const bool closesShort = position->quantity < 0.0 && fill.isBuy;
        if (!closesLong && !closesShort) return;

        const double closingQuantity = std::min(fill.quantity, std::abs(position->quantity));
        if (closesLong) {
            realizedPnL += closingQuantity * (fill.price - position->averagePrice);
        } else {
            realizedPnL += closingQuantity * (position->averagePrice - fill.price);
        }
    }

    void markToMarket(const PositionManager& positions,
                      const std::string& symbol,
                      double price)
    {
        const Position* position = positions.get(symbol);
        if (position == nullptr) { unrealizedPnL = 0.0; return; }
        unrealizedPnL = position->quantity * (price - position->averagePrice);
    }

    double totalPnL() const
    {
        return realizedPnL + unrealizedPnL - totalFees;
    }

    double realizedPnL = 0.0;
    double unrealizedPnL = 0.0;
    double totalFees = 0.0;
};

}
