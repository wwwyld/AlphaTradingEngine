#pragma once
#include "FillEvent.h"
#include "PositionManager.h"
#include <algorithm>
#include <cmath>
#include <string>
namespace account {
class PnLEngine {
public:
    void onFill(const FillEvent& fill, const PositionManager& positions) {
        const Position* position = positions.get(fill.symbol);
        if (position == nullptr || !std::isfinite(fill.quantity) || !std::isfinite(fill.price) ||
            fill.quantity <= 0.0 || fill.price <= 0.0) return;
        const double oldQuantity = position->quantity;
        const bool closesLong = !fill.isBuy && oldQuantity > 0.0;
        const bool closesShort = fill.isBuy && oldQuantity < 0.0;
        if (!closesLong && !closesShort) return;
        const double closingQuantity = std::min(std::abs(oldQuantity), fill.quantity);
        const double direction = oldQuantity > 0.0 ? 1.0 : -1.0;
        realizedPnL += (fill.price - position->averagePrice) * closingQuantity * direction;
    }
    void recordFee(double fee) {
        if (std::isfinite(fee) && fee >= 0.0) feesPaid += fee;
    }
    void markToMarket(const PositionManager& positions, const std::string& symbol, double price) {
        const Position* position = positions.get(symbol);
        if (position == nullptr || !std::isfinite(price) || price <= 0.0) return;
        unrealizedPnL = position->quantity * (price - position->averagePrice);
    }
    void recordFunding(double cashAdjustment) {\n        if (std::isfinite(cashAdjustment)) fundingNet += cashAdjustment;\n    }\n    double totalPnL() const { return realizedPnL + unrealizedPnL - feesPaid + fundingNet; }
    double realizedPnL = 0.0;
    double unrealizedPnL = 0.0;
    double feesPaid = 0.0;\n    double fundingNet = 0.0;
};
}
