#pragma once

#include <algorithm>
#include <cmath>

namespace research {

struct SharedPortfolioRiskBudgetConfig {
    double maxRiskFraction = 0.01;
    double maxGrossLeverage = 1.0;
};

struct SharedPortfolioRiskSnapshot {
    double markedEquity = 0.0;
    double openStopRisk = 0.0;
    double openGrossNotional = 0.0;
};

struct SharedPortfolioEntryAssessment {
    bool valid = false;
    bool accepted = false;
    double requestedQuantity = 0.0;
    double approvedQuantity = 0.0;
    double riskCapacityBefore = 0.0;
    double notionalCapacityBefore = 0.0;
    double candidateRisk = 0.0;
    double candidateNotional = 0.0;
};

// Stateless shared-account gate. Call it for every candidate in deterministic
// execution priority order, using a fresh snapshot after each accepted fill.
// riskPerUnit must already include adverse stop slippage and round-trip fees.
inline SharedPortfolioEntryAssessment assessSharedPortfolioEntry(
    const SharedPortfolioRiskSnapshot& account,
    const SharedPortfolioRiskBudgetConfig& limits,
    double requestedQuantity,
    double riskPerUnit,
    double notionalPerUnit) {
    SharedPortfolioEntryAssessment out;
    out.requestedQuantity = requestedQuantity;
    const double values[] = {
        account.markedEquity, account.openStopRisk, account.openGrossNotional,
        limits.maxRiskFraction, limits.maxGrossLeverage,
        requestedQuantity, riskPerUnit, notionalPerUnit
    };
    for (double value : values)
        if (!std::isfinite(value)) return out;
    if (account.markedEquity <= 0.0 || account.openStopRisk < 0.0 ||
        account.openGrossNotional < 0.0 || limits.maxRiskFraction <= 0.0 ||
        limits.maxRiskFraction > 1.0 || limits.maxGrossLeverage <= 0.0 ||
        requestedQuantity <= 0.0 || riskPerUnit <= 0.0 ||
        notionalPerUnit <= 0.0) return out;

    out.valid = true;
    const double riskCap = account.markedEquity * limits.maxRiskFraction;
    const double notionalCap = account.markedEquity * limits.maxGrossLeverage;
    out.riskCapacityBefore = std::max(0.0, riskCap - account.openStopRisk);
    out.notionalCapacityBefore = std::max(0.0, notionalCap - account.openGrossNotional);

    const double riskLimitedQty = out.riskCapacityBefore / riskPerUnit;
    const double notionalLimitedQty = out.notionalCapacityBefore / notionalPerUnit;
    out.approvedQuantity = std::min(
        requestedQuantity, std::min(riskLimitedQty, notionalLimitedQty));
    const double epsilon = 1e-10 * std::max(1.0, requestedQuantity);
    if (out.approvedQuantity < epsilon) out.approvedQuantity = 0.0;
    out.candidateRisk = out.approvedQuantity * riskPerUnit;
    out.candidateNotional = out.approvedQuantity * notionalPerUnit;
    out.accepted = out.approvedQuantity > 0.0;
    return out;
}

} // namespace research
