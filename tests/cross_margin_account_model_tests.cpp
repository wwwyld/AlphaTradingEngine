#include "research/CrossMarginAccountModel.h"

#include <cmath>
#include <iostream>
#include <vector>

namespace {
bool near(double a, double b, double eps = 1e-8) {
    return std::abs(a - b) <= eps;
}
}

int main() {
    using namespace research;
    const std::vector<CrossMarginBracket> tiers{
        {0.0, 500000.0, 0.004, 0.0},
        {500000.0, 5000000.0, 0.005, 500.0},
        {5000000.0, 0.0, 0.01, 25500.0}
    };
    if (!validCrossMarginBrackets(tiers)) return 1;

    const auto sizing = sizeCrossMarginEntry(10000.0, 100000.0, 5.0, 0.0005);
    if (!sizing.valid || !near(sizing.targetNotional, 50000.0) ||
        !near(sizing.approvedNotional, 10000.0 / 0.2005) ||
        !near(sizing.initialMargin + sizing.entryFee, 10000.0) ||
        !near(sizing.actualLeverage, 5.0)) {
        std::cerr << "5x entry sizing must reserve the opening commission\n";
        return 7;
    }

    CrossMarginAccount account;
    account.walletBalance = 10000.0;
    account.positions.push_back({0.1, 100000.0, 100000.0, 5.0, true});
    const auto opened = evaluateSingleShortCrossMargin(account, tiers);
    if (!opened.valid || !near(opened.grossNotional, 10000.0) ||
        !near(opened.initialMargin, 2000.0) ||
        !near(opened.maintenanceMargin, 40.0) ||
        !near(opened.availableBalance, 8000.0) ||
        !near(opened.liquidationPrice, 199203.187250996)) {
        std::cerr << "initial cross-margin snapshot mismatch\n";
        return 2;
    }

    account.positions[0].markPrice = 119000.0;
    const auto stressed = evaluateSingleShortCrossMargin(account, tiers);
    if (!stressed.valid || !near(stressed.unrealizedPnl, -1900.0) ||
        stressed.liquidationTriggered) {
        std::cerr << "cross margin should survive this adverse move\n";
        return 3;
    }

    account.positions[0].markPrice = 199700.0;
    const auto liquidating = evaluateSingleShortCrossMargin(account, tiers);
    if (!liquidating.valid || !liquidating.liquidationTriggered) {
        std::cerr << "mark price beyond liquidation must trigger liquidation\n";
        return 4;
    }

    account.positions.push_back({0.01, 100000.0, 100000.0, 5.0, true});
    if (evaluateSingleShortCrossMargin(account, tiers).valid) {
        std::cerr << "unsupported multi-position account must fail closed\n";
        return 5;
    }

    const std::vector<CrossMarginBracket> tierBoundary{
        {0.0, 500000.0, 0.004, 0.0},
        {500000.0, 5000000.0, 0.005, 500.0},
        {5000000.0, 0.0, 0.01, 25500.0}
    };
    const double tieredLiq = crossShortLiquidationPrice(
        1000000.0, 5.0, 100000.0, tierBoundary);
    if (!(tieredLiq > 0.0) || tieredLiq * 5.0 < 500000.0 ||
        tieredLiq * 5.0 >= 5000000.0) {
        std::cerr << "liquidation solver must select the matching notional tier\\n";
        return 8;
    }

    auto publishedCap = tiers;
    publishedCap.back().notionalCap = 10000000.0;
    if (!validCrossMarginBrackets(publishedCap) ||
        crossMarginBracketFor(publishedCap, 10000001.0) != nullptr) {
        std::cerr << "exposure beyond the final published tier must fail closed\\n";
        return 9;
    }

    auto broken = tiers;
    broken[0].maintenanceMarginRate = 0.0;
    if (validCrossMarginBrackets(broken)) return 6;

    std::cout << "cross margin account model tests passed\n";
    return 0;
}
