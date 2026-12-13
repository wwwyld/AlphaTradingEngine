#pragma once
#include "AccountManager.h"
#include "core/Execution.h"
#include <algorithm>
#include <cmath>
#include <string>
namespace account {
inline bool executionPositionMatchesLedger(const AccountManager& account,
                                           const Execution& execution,
                                           const std::string& symbol,
                                           double tolerance = 1e-8) {
    if (symbol.empty() || !std::isfinite(tolerance) || tolerance < 0.0) return false;
    const auto* position = account.positions().get(symbol);
    const double ledgerQty = position ? position->quantity : 0.0;
    const double executionQty = execution.positionQty();
    const double ledgerAverage = position ? position->averagePrice : 0.0;
    const double executionAverage = execution.avgEntryPrice();
    if (!std::isfinite(ledgerQty) || !std::isfinite(executionQty) ||
        !std::isfinite(ledgerAverage) || !std::isfinite(executionAverage) ||
        std::abs(ledgerQty - executionQty) > tolerance) return false;
    if (std::abs(ledgerQty) <= tolerance && std::abs(executionQty) <= tolerance)
        return std::abs(ledgerAverage) <= tolerance && std::abs(executionAverage) <= tolerance;
    const double priceTolerance = tolerance *
        std::max(1.0, std::max(std::abs(ledgerAverage), std::abs(executionAverage)));
    return std::abs(ledgerAverage - executionAverage) <= priceTolerance;
}
inline bool executionHasNoPendingOrders(const Execution& execution) {
    return execution.openOrders().empty();
}
inline bool executionPositionHasProtectiveStop(const Execution& execution,
                                               double tolerance = 1e-8) {
    const double quantity = execution.positionQty();
    const double stop = execution.activeStopPrice();
    const double entry = execution.avgEntryPrice();
    if (!std::isfinite(quantity) || !std::isfinite(stop) || !std::isfinite(entry) ||
        !std::isfinite(tolerance) || tolerance < 0.0) return false;
    if (std::abs(quantity) <= tolerance) return std::abs(stop) <= tolerance;
    if (stop <= 0.0 || entry <= 0.0) return false;
    return stop > 0.0 && entry > 0.0;
}
}
