#include "core/RiskManager.h"
#include <algorithm>
#include <cmath>

RiskManager::RiskManager(RiskConfig config)
    : config(config), consecutiveLosses(0), dailyPnl(0.0), halted(false) {}

PositionSizeResult RiskManager::calculatePositionSize(double entryPrice, double stopPrice) const {
    if (!std::isfinite(entryPrice) || !std::isfinite(stopPrice) ||
        entryPrice <= 0.0 || stopPrice <= 0.0 || entryPrice == stopPrice) {
        return {false, 0.0, 0.0, 0.0, "invalid entry or stop price"};
    }
    if (!std::isfinite(config.accountEquity) || config.accountEquity <= 0.0 ||
        !std::isfinite(config.maxLeverage) || config.maxLeverage <= 0.0 ||
        !std::isfinite(config.maxRiskPerTrade) || config.maxRiskPerTrade <= 0.0 ||
        !std::isfinite(config.takerFeeRate) || !std::isfinite(config.slippageRate) ||
        config.takerFeeRate < 0.0 || config.slippageRate < 0.0 ||
        !std::isfinite(config.maxAbsPositionQty) || !std::isfinite(config.maxOrderNotional) ||
        config.maxAbsPositionQty <= 0.0 || config.maxOrderNotional <= 0.0) {
        return {false, 0.0, 0.0, 0.0, "invalid risk configuration"};
    }

    const double riskBudget = std::min(config.maxRiskPerTrade, config.accountEquity * 0.01);
    // Estimate round-trip stop loss: price movement + taker fees + adverse slippage
    // on both entry and exit notionals.
    const double priceRiskPerUnit = std::abs(entryPrice - stopPrice);
    const double costRate = config.takerFeeRate + config.slippageRate;
    const double costPerUnit = (entryPrice + stopPrice) * costRate;
    const double lossPerUnit = priceRiskPerUnit + costPerUnit;
    if (!std::isfinite(lossPerUnit) || lossPerUnit <= 0.0) {
        return {false, 0.0, 0.0, 0.0, "invalid loss per unit"};
    }

    const double leverageNotionalCap = config.accountEquity * config.maxLeverage;
    const double notionalCap = std::min(config.maxOrderNotional, leverageNotionalCap);
    const double quantityCap = std::min(config.maxAbsPositionQty, notionalCap / entryPrice);
    const double rawQuantity = riskBudget / lossPerUnit;
    const double quantity = std::min(rawQuantity, quantityCap);
    if (!std::isfinite(quantity) || quantity <= 0.0) {
        return {false, 0.0, 0.0, 0.0, "calculated quantity is zero"};
    }

    const double notional = quantity * entryPrice;
    const double estimatedLoss = quantity * lossPerUnit;
    return {true, quantity, estimatedLoss, notional,
            quantity < rawQuantity ? "approved; capped by position/notional/leverage limits"
                                   : "approved"};
}

void RiskManager::pruneOrderWindow(std::int64_t nowEpochSec) {
    while (!orderTimes.empty() && nowEpochSec - orderTimes.front() >= 60) {
        orderTimes.pop_front();
    }
}

RiskDecision RiskManager::evaluate(const Signal& signal,
                                   double currentPrice,
                                   double currentPositionQty,
                                   std::int64_t nowEpochSec) {
    if (halted) {
        return {false, "circuit breaker active"};
    }

    if (signal.action == SignalAction::HOLD) {
        return {false, "hold signal"};
    }

    if (!std::isfinite(signal.qty) || !std::isfinite(currentPrice) || !std::isfinite(currentPositionQty) ||
        signal.qty <= 0.0 || currentPrice <= 0.0) {
        return {false, "invalid quantity or price"};
    }

    const double side = (signal.action == SignalAction::BUY) ? 1.0 : -1.0;
    const double projected = currentPositionQty + side * signal.qty;
    // Opposite-side orders that cross through flat also open new exposure.
    const bool increasesExposure = currentPositionQty * side >= -1e-12 ||
        signal.qty > std::abs(currentPositionQty) + 1e-12;
    const bool reducingExposure = !increasesExposure;
    if (increasesExposure && std::abs(projected) > config.maxAbsPositionQty) {
        return {false, "position limit exceeded"};
    }
    if (increasesExposure) {
        if (!std::isfinite(signal.stopPrice) || signal.stopPrice <= 0.0 ||
            (signal.action == SignalAction::BUY && signal.stopPrice >= currentPrice) ||
            (signal.action == SignalAction::SELL && signal.stopPrice <= currentPrice)) {
            return {false, "opening order requires a valid protective stop"};
        }
        const auto sizing = calculatePositionSize(currentPrice, signal.stopPrice);
        if (!sizing.approved || signal.qty > sizing.quantity + 1e-12) {
            return {false, sizing.approved ? "per-trade risk budget exceeded" : sizing.reason};
        }
    }

    pruneOrderWindow(nowEpochSec);
    if (static_cast<int>(orderTimes.size()) >= config.maxOrdersPerMinute) {
        return {false, "order rate limit exceeded"};
    }

    const double notional = signal.qty * currentPrice;
    if (!reducingExposure && (notional > config.maxOrderNotional ||
        notional > config.accountEquity * config.maxLeverage)) {
        return {false, "order notional/leverage limit exceeded"};
    }

    orderTimes.push_back(nowEpochSec);
    return {true, "approved"};
}

void RiskManager::recordTradePnl(double realizedPnl) {
    dailyPnl += realizedPnl;
    if (realizedPnl < 0.0) {
        consecutiveLosses++;
    } else {
        consecutiveLosses = 0;
    }

    if (consecutiveLosses >= config.maxConsecutiveLosses || dailyPnl <= -config.maxDailyLoss) {
        halted = true;
    }
}

void RiskManager::resetDaily() {
    dailyPnl = 0.0;
    consecutiveLosses = 0;
    halted = false;
    orderTimes.clear();
}

bool RiskManager::isHalted() const {
    return halted;
}
