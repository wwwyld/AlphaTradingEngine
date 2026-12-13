#pragma once

#include "FillEvent.h"
#include "Position.h"

#include <string>
#include <unordered_map>

namespace account {

class PositionManager
{
public:
    void onFill(const FillEvent& fill)
    {
        auto& position = positions_[fill.symbol];
        const double signedQuantity = fill.isBuy ? fill.quantity : -fill.quantity;
        const double oldQuantity = position.quantity;

        if (oldQuantity == 0.0 || (oldQuantity > 0.0 && signedQuantity > 0.0) ||
            (oldQuantity < 0.0 && signedQuantity < 0.0)) {
            const double newQuantity = oldQuantity + signedQuantity;
            if (newQuantity != 0.0) {
                position.averagePrice =
                    (position.averagePrice * oldQuantity + fill.price * signedQuantity) /
                    newQuantity;
            }
            position.quantity = newQuantity;
            return;
        }

        position.quantity = oldQuantity + signedQuantity;
        if (position.quantity == 0.0) {
            position.averagePrice = 0.0;
        } else if ((oldQuantity > 0.0 && position.quantity < 0.0) ||
                   (oldQuantity < 0.0 && position.quantity > 0.0)) {
            position.averagePrice = fill.price;
        }
    }

    void restore(const Position& position)
    {
        positions_.clear();
        if (!position.symbol.empty() && position.quantity != 0.0)
            positions_[position.symbol] = position;
    }

    const Position* get(const std::string& symbol) const
    {
        const auto it = positions_.find(symbol);
        return it == positions_.end() ? nullptr : &it->second;
    }

private:
    std::unordered_map<std::string, Position> positions_;
};

}
