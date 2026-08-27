#pragma once

#include "Position.h"

#include <string>
#include <unordered_map>

namespace account {

struct FillEvent
{
    std::string symbol;
    double quantity = 0.0;
    double price = 0.0;
    bool isBuy = true;
};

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

        const double closeQuantity = std::min(std::abs(oldQuantity), std::abs(signedQuantity));
        position.quantity = oldQuantity + signedQuantity;
        if (position.quantity == 0.0) {
            position.averagePrice = 0.0;
        } else if ((oldQuantity > 0.0 && position.quantity < 0.0) ||
                   (oldQuantity < 0.0 && position.quantity > 0.0)) {
            position.averagePrice = fill.price;
        }
        (void)closeQuantity;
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
