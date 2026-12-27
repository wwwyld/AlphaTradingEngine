#include "research/ResearchExecutionAdapter.h"

#include <cmath>
#include <iostream>

namespace {
bool closeTo(double a, double b, double eps = 1e-8) {
    return std::abs(a - b) <= eps;
}
}

int main() {
    research::ResearchAccountLedger ledger(10000.0);
    research::ResearchExecutionAdapter adapter(ledger);
    if (!adapter.valid()) return 1;

    // Adapter fee/slippage assumptions must match the ledger risk model.
    research::ResearchLedgerConfig ledgerConfig;
    research::ResearchAccountLedger mismatchedLedger(10000.0, ledgerConfig);
    research::ResearchExecutionAdapterConfig mismatchedCosts;
    mismatchedCosts.takerFeeRate = 0.001;
    research::ResearchExecutionAdapter mismatchedAdapter(mismatchedLedger, mismatchedCosts);
    if (mismatchedAdapter.valid()) return 12;

    // Fees must be reserved before admitting an order at the 1x notional boundary.
    research::ResearchAccountLedger boundaryLedger(10000.0);
    research::ResearchExecutionAdapter boundaryAdapter(boundaryLedger);
    if (boundaryAdapter.markToMarket(60000.0, 900) !=
        research::ResearchEventResult::Applied) return 17;
    research::ResearchExecutionRequest boundary;
    boundary.requestId = "adapter-one-x-boundary";
    boundary.signedQuantity = 10000.0 / 60012.0;
    boundary.expectedPrice = 60000.0;
    boundary.stopPrice = 59900.0;
    boundary.timestampMs = 900;
    if (boundaryAdapter.execute(boundary).status !=
        research::ResearchExecutionStatus::RiskRejected) return 13;

    // A fresh mark at the event timestamp is mandatory before execution.
    research::ResearchExecutionRequest withoutMark;
    withoutMark.requestId = "adapter-without-mark";
    withoutMark.signedQuantity = 0.01;
    withoutMark.expectedPrice = 60000.0;
    withoutMark.stopPrice = 59000.0;
    withoutMark.timestampMs = 1000;
    if (adapter.execute(withoutMark).status !=
        research::ResearchExecutionStatus::InvalidRequest) return 14;
    if (adapter.markToMarket(60000.0, 1000) !=
        research::ResearchEventResult::Applied) return 15;

    // A long entry must be risk-approved and apply fee/slippage exactly once.
    research::ResearchExecutionRequest entry;
    entry.requestId = "adapter-long-entry";
    entry.signedQuantity = 0.01;
    entry.expectedPrice = 60000.0;
    entry.stopPrice = 59000.0;
    entry.timestampMs = 1000;
    const auto opened = adapter.execute(entry);
    if (opened.status != research::ResearchExecutionStatus::Filled ||
        !opened.hasFill || !closeTo(opened.fill.price, 60012.0) ||
        !closeTo(opened.fill.feeAmount, 0.30006) ||
        !closeTo(opened.snapshot.signedPositionQty, 0.01) ||
        !closeTo(opened.snapshot.totalTradingFees, 0.30006)) return 2;

    // Replaying the same request cannot create a second fill.
    if (adapter.execute(entry).status !=
        research::ResearchExecutionStatus::DuplicateRequest) return 3;

    // Rejected risk requests must not mutate the account.
    research::ResearchExecutionRequest oversized;
    oversized.requestId = "adapter-oversized";
    oversized.signedQuantity = 1.0;
    oversized.expectedPrice = 60000.0;
    oversized.stopPrice = 59000.0;
    oversized.timestampMs = 1100;
    if (adapter.markToMarket(60000.0, 1100) !=
        research::ResearchEventResult::Applied) return 16;
    const auto beforeReject = adapter.snapshot();
    const auto rejected = adapter.execute(oversized);
    if (rejected.status != research::ResearchExecutionStatus::RiskRejected ||
        !closeTo(adapter.snapshot().walletBalance, beforeReject.walletBalance) ||
        !closeTo(adapter.snapshot().signedPositionQty, beforeReject.signedPositionQty))
        return 4;

    // Funding requires a mark at the exact funding timestamp.
    if (adapter.applyFunding({"adapter-funding", 2000, 0.0001}) !=
        research::ResearchEventResult::InvalidInput) return 5;
    if (adapter.markToMarket(61000.0, 2000) !=
        research::ResearchEventResult::Applied) return 6;
    if (adapter.applyFunding({"adapter-funding", 2000, 0.0001}) !=
        research::ResearchEventResult::Applied) return 7;
    if (!closeTo(adapter.snapshot().cumulativeFunding, -0.061)) return 8;

    // A reduce-only sell closes part of the long without reversing it.
    if (adapter.markToMarket(61000.0, 3000) !=
        research::ResearchEventResult::Applied) return 18;
    research::ResearchExecutionRequest partial;
    partial.requestId = "adapter-partial-close";
    partial.signedQuantity = -0.004;
    partial.expectedPrice = 61000.0;
    partial.stopPrice = 59000.0;
    partial.timestampMs = 3000;
    partial.reduceOnly = true;
    const auto reduced = adapter.execute(partial);
    if (reduced.status != research::ResearchExecutionStatus::Filled ||
        !closeTo(reduced.snapshot.signedPositionQty, 0.006)) return 9;

    if (adapter.markToMarket(61000.0, 4000) !=
        research::ResearchEventResult::Applied) return 19;
    research::ResearchExecutionRequest reverse;
    reverse.requestId = "adapter-reduce-only-reversal";
    reverse.signedQuantity = -0.01;
    reverse.expectedPrice = 61000.0;
    reverse.stopPrice = 59000.0;
    reverse.timestampMs = 4000;
    reverse.reduceOnly = true;
    if (adapter.execute(reverse).status !=
        research::ResearchExecutionStatus::RiskRejected ||
        !closeTo(adapter.snapshot().signedPositionQty, 0.006)) return 10;

    // Short execution must apply adverse sell slippage and receive positive funding.
    research::ResearchAccountLedger shortLedger(10000.0);
    research::ResearchExecutionAdapter shortAdapter(shortLedger);
    if (shortAdapter.markToMarket(60000.0, 1000) !=
        research::ResearchEventResult::Applied) return 20;
    research::ResearchExecutionRequest shortEntry;
    shortEntry.requestId = "adapter-short-entry";
    shortEntry.signedQuantity = -0.01;
    shortEntry.expectedPrice = 60000.0;
    shortEntry.stopPrice = 61000.0;
    shortEntry.timestampMs = 1000;
    const auto shortOpened = shortAdapter.execute(shortEntry);
    if (shortOpened.status != research::ResearchExecutionStatus::Filled ||
        !closeTo(shortOpened.fill.price, 59988.0) ||
        !closeTo(shortOpened.fill.feeAmount, 0.29994) ||
        !closeTo(shortOpened.snapshot.signedPositionQty, -0.01)) return 21;
    if (shortAdapter.markToMarket(59000.0, 2000) !=
        research::ResearchEventResult::Applied) return 22;
    if (shortAdapter.applyFunding({"adapter-short-funding", 2000, 0.0001}) !=
        research::ResearchEventResult::Applied ||
        !closeTo(shortAdapter.snapshot().cumulativeFunding, 0.059)) return 23;

    // Older events are rejected before they reach the ledger.
    if (adapter.markToMarket(60000.0, 2500) !=
        research::ResearchEventResult::InvalidInput) return 11;

    std::cout << "research execution adapter tests passed\n";
    return 0;
}
