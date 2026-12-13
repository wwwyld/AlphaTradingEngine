#include "core/RiskManager.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

RiskManager::RiskManager(RiskConfig config)
    : config(config), consecutiveLosses(0), dailyPnl(0.0), halted(false) {
    if (!std::isfinite(config.maxAbsPositionQty) || config.maxAbsPositionQty <= 0.0 ||
        !std::isfinite(config.maxOrderNotional) || config.maxOrderNotional <= 0.0 ||
        config.maxOrdersPerMinute <= 0 || config.maxConsecutiveLosses <= 0 ||
        !std::isfinite(config.maxDailyLoss) || config.maxDailyLoss <= 0.0 ||
        !std::isfinite(config.riskPerTrade) || config.riskPerTrade <= 0.0 || config.riskPerTrade > 0.02 ||
        !std::isfinite(config.maxLeverage) || config.maxLeverage <= 0.0 || config.maxLeverage > 1.0)
        throw std::invalid_argument("risk_config_limits_must_be_finite_and_positive");
}

void RiskManager::pruneOrderWindow(std::int64_t nowEpochSec) {
    while (!orderTimes.empty() && nowEpochSec - orderTimes.front() >= 60)
        orderTimes.pop_front();
}

RiskDecision RiskManager::evaluateSized(const Signal& signal, double currentPrice,
                                        double currentPositionQty, double equity,
                                        std::int64_t nowEpochSec) {
    if (!std::isfinite(equity) || equity <= 0.0 || !std::isfinite(currentPrice) ||
        currentPrice <= 0.0 || !std::isfinite(currentPositionQty))
        return {false, "invalid equity, price, or position", 0.0};
    if (signal.action != SignalAction::BUY && signal.action != SignalAction::SELL)
        return {false, "hold signal", 0.0};
    if (!std::isfinite(signal.stopPrice) || signal.stopPrice <= 0.0 ||
        (signal.action == SignalAction::BUY && signal.stopPrice >= currentPrice) ||
        (signal.action == SignalAction::SELL && signal.stopPrice <= currentPrice))
        return {false, "invalid stop price or stop on wrong side of entry", 0.0};

    const double stopDistance = std::abs(currentPrice - signal.stopPrice);
    const double riskQuantity = (equity * config.riskPerTrade) / stopDistance;
    const double notionalCap = std::min(config.maxOrderNotional, equity * config.maxLeverage);
    const double positionQtyCap = std::min(config.maxAbsPositionQty, notionalCap / currentPrice);
    const double direction = signal.action == SignalAction::BUY ? 1.0 : -1.0;
    const bool increasingExposure = currentPositionQty == 0.0 || currentPositionQty * direction > 0.0;
    const double remainingQty = increasingExposure
        ? std::max(0.0, positionQtyCap - std::abs(currentPositionQty))
        : std::abs(currentPositionQty) + positionQtyCap;
    const double quantity = std::min(riskQuantity, remainingQty);
    if (!std::isfinite(quantity) || quantity <= 0.0)
        return {false, "risk sizing produced zero quantity under 1x equity cap", 0.0};

    Signal sized = signal;
    sized.qty = quantity;
    const auto decision = evaluate(sized, currentPrice, currentPositionQty, nowEpochSec);
    if (!decision.approved) return {false, decision.reason, 0.0};
    return {true, "approved; risk_sized_at_1pct_equity_and_1x_max_leverage", quantity};
}

RiskDecision RiskManager::evaluate(const Signal& signal, double currentPrice,
                                   double currentPositionQty, std::int64_t nowEpochSec) {
    if (halted) return {false, "circuit breaker active", 0.0};
    if (signal.action == SignalAction::HOLD) return {false, "hold signal", 0.0};
    if (signal.symbol.empty() ||
        (signal.action != SignalAction::BUY && signal.action != SignalAction::SELL) ||
        !std::isfinite(signal.qty) || !std::isfinite(currentPrice) ||
        !std::isfinite(currentPositionQty) || signal.qty <= 0.0 || currentPrice <= 0.0)
        return {false, "invalid symbol, side, quantity, price, or position", 0.0};

    pruneOrderWindow(nowEpochSec);
    if (static_cast<int>(orderTimes.size()) >= config.maxOrdersPerMinute)
        return {false, "order rate limit exceeded", 0.0};

    const double side = signal.action == SignalAction::BUY ? 1.0 : -1.0;
    const double projected = currentPositionQty + side * signal.qty;
    if (std::abs(projected) > config.maxAbsPositionQty)
        return {false, "position limit exceeded", 0.0};
    if (signal.qty * currentPrice > config.maxOrderNotional)
        return {false, "order notional limit exceeded", 0.0};

    orderTimes.push_back(nowEpochSec);
    return {true, "approved", signal.qty};
}

void RiskManager::recordTradePnl(double realizedPnl) {
    if (!std::isfinite(realizedPnl)) { halted = true; return; }
    dailyPnl += realizedPnl;
    if (realizedPnl < 0.0) ++consecutiveLosses;
    else consecutiveLosses = 0;
    if (consecutiveLosses >= config.maxConsecutiveLosses || dailyPnl <= -config.maxDailyLoss)
        halted = true;
}
void RiskManager::resetDaily() {
    dailyPnl = 0.0; consecutiveLosses = 0; halted = false; orderTimes.clear();
}
bool RiskManager::isHalted() const { return halted; }
