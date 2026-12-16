#include "research/SharedPortfolioRiskBudget.h"

#include <cmath>
#include <iostream>

namespace {
bool near(double a, double b, double tolerance = 1e-9) {
    return std::abs(a - b) <= tolerance;
}
}

int main() {
    research::SharedPortfolioRiskBudgetConfig limits;
    limits.maxRiskFraction = 0.01;
    limits.maxGrossLeverage = 1.0;

    // A trend sleeve has already consumed 70 USDT of the single 100 USDT
    // account risk budget. The grid can consume only the remaining 30 USDT.
    research::SharedPortfolioRiskSnapshot account{10000.0, 70.0, 4000.0};
    const auto grid = research::assessSharedPortfolioEntry(
        account, limits, 1.0, 50.0, 1000.0);
    if (!grid.valid || !grid.accepted ||
        !near(grid.approvedQuantity, 0.6) ||
        !near(grid.candidateRisk, 30.0) ||
        !near(grid.candidateNotional, 600.0)) {
        std::cerr << "shared risk cap must include trend inventory\n";
        return 1;
    }

    // Reverse the sleeves: an existing grid position consumes the budget
    // before the trend signal is considered.
    account.openStopRisk = 90.0;
    const auto trend = research::assessSharedPortfolioEntry(
        account, limits, 2.0, 20.0, 1000.0);
    if (!trend.valid || !trend.accepted ||
        !near(trend.approvedQuantity, 0.5) ||
        !near(trend.candidateRisk, 10.0)) {
        std::cerr << "trend entry must respect grid risk consumption\n";
        return 2;
    }

    // Gross notional is shared independently from stop risk.
    account.openStopRisk = 0.0;
    account.openGrossNotional = 9500.0;
    const auto leverageLimited = research::assessSharedPortfolioEntry(
        account, limits, 1.0, 1.0, 1000.0);
    if (!leverageLimited.valid || !leverageLimited.accepted ||
        !near(leverageLimited.approvedQuantity, 0.5) ||
        !near(leverageLimited.candidateNotional, 500.0)) {
        std::cerr << "aggregate gross notional must respect 1x leverage\n";
        return 3;
    }

    // No remaining capacity must fail closed.
    account.openGrossNotional = 10000.0;
    const auto blocked = research::assessSharedPortfolioEntry(
        account, limits, 1.0, 1.0, 1000.0);
    if (!blocked.valid || blocked.accepted || blocked.approvedQuantity != 0.0)
        return 4;

    // Invalid values are rejected rather than silently normalized.
    const auto invalid = research::assessSharedPortfolioEntry(
        account, limits, 1.0, -1.0, 1000.0);
    if (invalid.valid || invalid.accepted) return 5;

    std::cout << "shared portfolio risk budget tests passed\n";
    return 0;
}
