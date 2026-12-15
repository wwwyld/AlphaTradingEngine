#pragma once

#include <cmath>
#include <string>

namespace risk {

struct PositionSizingConfig {
    double riskFraction = 0.01;
    // Multiplier supplied by the sentiment/risk layer; 1.0 means no adjustment.
    double riskMultiplier = 1.0;
    double maxLeverage = 1.0;
    // Must be populated from the exchange symbol filters before live use.
    double quantityStep = 0.0;
    double minQuantity = 0.0;
    double takerFeeRate = 0.0005;
    double slippageBps = 2.0;
};

struct PositionSizingResult {
    bool approved = false;
    double quantity = 0.0;
    double riskBudget = 0.0;
    double estimatedStopLoss = 0.0;
    double estimatedCosts = 0.0;
    double estimatedTotalLoss = 0.0;
    double notional = 0.0;
    double leverage = 0.0;
    std::string reason;
};

// Sizes from stop distance plus estimated entry/exit fees and adverse slippage.
// Funding, stop gaps and extreme liquidity events remain outside this estimate.
inline PositionSizingResult calculatePositionSize(
    double equity,
    double entryPrice,
    double stopPrice,
    bool isLong,
    const PositionSizingConfig& config = {}) {

    PositionSizingResult result;
    if (!std::isfinite(equity) || !std::isfinite(entryPrice) ||
        !std::isfinite(stopPrice) || !std::isfinite(config.riskFraction) || !std::isfinite(config.riskMultiplier) ||
        !std::isfinite(config.maxLeverage) || !std::isfinite(config.quantityStep) ||
        !std::isfinite(config.minQuantity) || !std::isfinite(config.takerFeeRate) ||
        !std::isfinite(config.slippageBps) || equity <= 0.0 ||
        entryPrice <= 0.0 || stopPrice <= 0.0) {
        result.reason = "invalid or non-finite input";
        return result;
    }
    if (config.riskFraction <= 0.0 || config.riskFraction > 1.0 ||
        config.riskMultiplier <= 0.0 || config.riskMultiplier > 1.0 ||
        config.maxLeverage <= 0.0 || config.quantityStep <= 0.0 ||
        config.minQuantity <= 0.0 || config.takerFeeRate < 0.0 ||
        config.takerFeeRate > 0.1 || config.slippageBps < 0.0 ||
        config.slippageBps >= 10000.0) {
        result.reason = "invalid sizing configuration";
        return result;
    }
    if ((isLong && stopPrice >= entryPrice) ||
        (!isLong && stopPrice <= entryPrice)) {
        result.reason = "stop price is on the wrong side of entry";
        return result;
    }

    const double slippage = config.slippageBps / 10000.0;
    const double entryExecution = isLong
        ? entryPrice * (1.0 + slippage)
        : entryPrice * (1.0 - slippage);
    const double stopExecution = isLong
        ? stopPrice * (1.0 - slippage)
        : stopPrice * (1.0 + slippage);
    const double priceLossPerUnit = isLong
        ? entryExecution - stopExecution
        : stopExecution - entryExecution;
    const double feePerUnit = (entryExecution + stopExecution) * config.takerFeeRate;
    const double totalRiskPerUnit = priceLossPerUnit + feePerUnit;
    if (!std::isfinite(totalRiskPerUnit) || totalRiskPerUnit <= 0.0) {
        result.reason = "invalid estimated risk per unit";
        return result;
    }

    result.riskBudget = equity * config.riskFraction * config.riskMultiplier;
    const double riskLimitedQty = result.riskBudget / totalRiskPerUnit;
    const double leverageLimitedQty = (equity * config.maxLeverage) / entryExecution;
    const double rawQty = riskLimitedQty < leverageLimitedQty
        ? riskLimitedQty : leverageLimitedQty;

    const double steps = std::floor(rawQty / config.quantityStep + 1e-12);
    result.quantity = steps * config.quantityStep;
    if (!std::isfinite(result.quantity) || result.quantity < config.minQuantity) {
        result.quantity = 0.0;
        result.reason = "calculated quantity is below minimum";
        return result;
    }

    result.notional = result.quantity * entryExecution;
    result.estimatedStopLoss = result.quantity * priceLossPerUnit;
    result.estimatedCosts = result.quantity * feePerUnit;
    result.estimatedTotalLoss = result.estimatedStopLoss + result.estimatedCosts;
    result.leverage = result.notional / equity;
    if (result.estimatedTotalLoss > result.riskBudget + 1e-9 ||
        result.leverage > config.maxLeverage + 1e-9) {
        result.quantity = 0.0;
        result.notional = 0.0;
        result.estimatedStopLoss = 0.0;
        result.estimatedCosts = 0.0;
        result.estimatedTotalLoss = 0.0;
        result.leverage = 0.0;
        result.reason = "rounded quantity exceeds risk or leverage limit";
        return result;
    }

    result.approved = true;
    result.reason = "approved";
    return result;
}

} // namespace risk
