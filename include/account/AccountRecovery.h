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
}
