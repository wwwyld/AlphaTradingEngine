#include "research/SharedPortfolioAccount.h"

#include <cmath>
#include <iostream>

namespace {
bool near(double a, double b, double tolerance = 1e-9) {
    return std::abs(a - b) <= tolerance;
}
}

int main() {
    research::SharedPortfolioAccountState account;
    account.realizedEquity = 10000.0;
    account.positions.push_back({1, research::SharedPortfolioSleeve::Trend,
        research::SharedPortfolioSide::Long, 0.02, 50000.0, 70.0, 1000.0, 40.0});
    account.positions.push_back({2, research::SharedPortfolioSleeve::DynamicGrid,
        research::SharedPortfolioSide::Short, 0.01, 50000.0, 20.0, 500.0, -15.0});

    const auto snapshot = research::buildSharedPortfolioAccountSnapshot(account);
    if (!snapshot.valid || !near(snapshot.markedEquity, 10025.0) ||
        !near(snapshot.openStopRisk, 90.0) ||
        !near(snapshot.openGrossNotional, 1500.0) ||
        snapshot.openPositions != 2 || snapshot.trendPositions != 1 ||
        snapshot.gridPositions != 1) {
        std::cerr << "shared account must aggregate both sleeves\n";
        return 1;
    }

    account.positions[1].stopRisk = -1.0;
    if (research::buildSharedPortfolioAccountSnapshot(account).valid) {
        std::cerr << "negative open risk must fail closed\n";
        return 2;
    }

    research::SharedPortfolioLedger ledger;
    research::SharedPortfolioLedgerEvent first;
    first.timestampMs = 60000;
    first.type = research::SharedPortfolioEventType::PositionOpened;
    first.sleeve = research::SharedPortfolioSleeve::Trend;
    first.positionId = 1;
    first.price = 50000.0;
    first.quantity = 0.02;
    if (!ledger.append(first)) return 3;

    auto second = first;
    second.timestampMs = 60000;
    second.type = research::SharedPortfolioEventType::FundingCharged;
    second.funding = -0.5;
    if (!ledger.append(second) || ledger.events().size() != 2 ||
        ledger.events()[0].sequence != 1 || ledger.events()[1].sequence != 2)
        return 4;

    auto outOfOrder = first;
    outOfOrder.timestampMs = 59999;
    if (ledger.append(outOfOrder) || ledger.events().size() != 2) {
        std::cerr << "ledger must reject backward timestamps\n";
        return 5;
    }

    auto nonFinite = first;
    nonFinite.timestampMs = 60001;
    nonFinite.fee = std::nan("");
    if (ledger.append(nonFinite)) return 6;

    std::cout << "shared portfolio account tests passed\n";
    return 0;
}
