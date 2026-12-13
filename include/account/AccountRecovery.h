#pragma once
#include "AccountManager.h"
#include "core/Execution.h"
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
    return std::isfinite(ledgerQty) && std::isfinite(executionQty) &&
           std::abs(ledgerQty - executionQty) <= tolerance;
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
    return quantity > 0.0 ? stop < entry : stop > entry;
}
}
