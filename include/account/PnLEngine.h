#pragma once

#include "FillEvent.h"
#include "PositionManager.h"

#include <string>

namespace account {

class PnLEngine
{
public:
    void onFill(const FillEvent& fill, const PositionManager& positions)
    {
        const Position* position = positions.get(fill.symbol);
        if (position == nullptr) return;

        if ((fill.isBuy && position->quantity < fill.quantity) ||
            (!fill.isBuy && position->quantity > -fill.quantity)) {
            const double closingQuantity = fill.quantity;
            if (fill.isBuy) {
                realizedPnL -= closingQuantity * (fill.price - position->averagePrice);
            } else {
                realizedPnL += closingQuantity * (fill.price - position->averagePrice);
            }
        }
    }

    void markToMarket(const PositionManager& positions,
                      const std::string& symbol,
                      double price)
    {
        const Position* position = positions.get(symbol);
        if (position == nullptr) return;
        unrealizedPnL = position->quantity * (price - position->averagePrice);
    }

    double totalPnL() const
    {
        return realizedPnL + unrealizedPnL;
    }

    double realizedPnL = 0.0;
    double unrealizedPnL = 0.0;
};

}
