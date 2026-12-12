#include "core/RiskManager.h"
#include <cmath>
#include <stdexcept>

RiskManager::RiskManager(RiskConfig config)
    : config(config), consecutiveLosses(0), dailyPnl(0.0), halted(false) {
    if (!std::isfinite(config.maxAbsPositionQty) || config.maxAbsPositionQty <= 0.0 ||
        !std::isfinite(config.maxOrderNotional) || config.maxOrderNotional <= 0.0 ||
        config.maxOrdersPerMinute <= 0 || config.maxConsecutiveLosses <= 0 ||
        !std::isfinite(config.maxDailyLoss) || config.maxDailyLoss <= 0.0) {
        throw std::invalid_argument("risk_config_limits_must_be_finite_and_positive");
    }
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

    if (signal.symbol.empty() ||
        (signal.action != SignalAction::BUY && signal.action != SignalAction::SELL) ||
        !std::isfinite(signal.qty) || !std::isfinite(currentPrice) ||
        !std::isfinite(currentPositionQty) || signal.qty <= 0.0 || currentPrice <= 0.0) {
        return {false, "invalid symbol, side, quantity, price, or position"};
    }

    pruneOrderWindow(nowEpochSec);
    if (static_cast<int>(orderTimes.size()) >= config.maxOrdersPerMinute) {
        return {false, "order rate limit exceeded"};
    }

    const double side = (signal.action == SignalAction::BUY) ? 1.0 : -1.0;
    const double projected = currentPositionQty + side * signal.qty;
    if (std::abs(projected) > config.maxAbsPositionQty) {
        return {false, "position limit exceeded"};
    }

    const double notional = signal.qty * currentPrice;
    if (notional > config.maxOrderNotional) {
        return {false, "order notional limit exceeded"};
    }

    orderTimes.push_back(nowEpochSec);
    return {true, "approved"};
}

void RiskManager::recordTradePnl(double realizedPnl) {
    if (!std::isfinite(realizedPnl)) {
        halted = true;
        return;
    }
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
