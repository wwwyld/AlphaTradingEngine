#pragma once

#include <cmath>
#include <string>

namespace risk {

struct PositionSizingConfig {
    double riskFraction = 0.01;
    double maxLeverage = 1.0;
    // Must be populated from the exchange symbol filters before live use.
    double quantityStep = 0.0;
    double minQuantity = 0.0;
};

struct PositionSizingResult {
    bool approved = false;
    double quantity = 0.0;
    double riskBudget = 0.0;
    double estimatedStopLoss = 0.0;
    double notional = 0.0;
    double leverage = 0.0;
    std::string reason;
};

// Calculates a stop-based position size, then caps it by the permitted
// account leverage. Fees, funding and gap/slippage risk are not included.
inline PositionSizingResult calculatePositionSize(
    double equity,
    double entryPrice,
    double stopPrice,
    bool isLong,
    const PositionSizingConfig& config = {}) {

    PositionSizingResult result;
    if (!std::isfinite(equity) || !std::isfinite(entryPrice) ||
        !std::isfinite(stopPrice) || !std::isfinite(config.riskFraction) ||
        !std::isfinite(config.maxLeverage) || !std::isfinite(config.quantityStep) ||
        !std::isfinite(config.minQuantity) || equity <= 0.0 ||
        entryPrice <= 0.0 || stopPrice <= 0.0) {
        result.reason = "invalid or non-finite input";
        return result;
    }
    if (config.riskFraction <= 0.0 || config.riskFraction > 1.0 ||
        config.maxLeverage <= 0.0 || config.quantityStep <= 0.0 ||
        config.minQuantity <= 0.0) {
        result.reason = "invalid sizing configuration";
        return result;
    }
    if ((isLong && stopPrice >= entryPrice) ||
        (!isLong && stopPrice <= entryPrice)) {
        result.reason = "stop price is on the wrong side of entry";
        return result;
    }

    const double stopDistance = std::abs(entryPrice - stopPrice);
    result.riskBudget = equity * config.riskFraction;
    const double riskLimitedQty = result.riskBudget / stopDistance;
    const double leverageLimitedQty = (equity * config.maxLeverage) / entryPrice;
    const double rawQty = riskLimitedQty < leverageLimitedQty
        ? riskLimitedQty : leverageLimitedQty;

    const double steps = std::floor(rawQty / config.quantityStep + 1e-12);
    result.quantity = steps * config.quantityStep;
    if (!std::isfinite(result.quantity) || result.quantity < config.minQuantity) {
        result.quantity = 0.0;
        result.reason = "calculated quantity is below minimum";
        return result;
    }

    result.notional = result.quantity * entryPrice;
    result.estimatedStopLoss = result.quantity * stopDistance;
    result.leverage = result.notional / equity;
    if (result.estimatedStopLoss > result.riskBudget + 1e-9 ||
        result.leverage > config.maxLeverage + 1e-9) {
        result.quantity = 0.0;
        result.notional = 0.0;
        result.estimatedStopLoss = 0.0;
        result.leverage = 0.0;
        result.reason = "rounded quantity exceeds risk or leverage limit";
        return result;
    }

    result.approved = true;
    result.reason = "approved";
    return result;
}

} // namespace risk
