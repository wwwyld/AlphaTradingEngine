#include "research/ResearchAccountLedger.h"
#include "research/RegimePortfolioBacktest.h"

#include <cmath>
#include <iostream>
#include <string>
#include <utility>

namespace {
bool closeTo(double a, double b, double eps = 1e-8) {
    return std::abs(a - b) <= eps;
}

research::ResearchFill makeFill(std::string id, bool buy, double qty,
                                double price, double fee, std::int64_t ts = 1) {
    research::ResearchFill f;
    f.fillId = std::move(id);
    f.orderId = "order-" + f.fillId;
    f.timestamp = ts;
    f.quantity = qty;
    f.price = price;
    f.feeAmount = fee;
    f.isBuy = buy;
    return f;
}

int testLongRoundTrip() {
    research::ResearchAccountLedger ledger(10000.0);
    if (!ledger.valid()) return 1;
    if (ledger.applyFill(makeFill("L-OPEN", true, 0.01, 60000.0, 0.30)) != research::LedgerResult::Applied) return 2;
    if (!ledger.markToMarket(61000.0)) return 3;
    const auto& open = ledger.snapshot();
    if (!closeTo(open.walletBalance, 9999.70) || !closeTo(open.unrealizedPnL, 10.0) ||
        !closeTo(open.equity, 10009.70) || !closeTo(open.grossNotional, 610.0) ||
        !closeTo(open.initialMargin, 610.0) || !closeTo(open.availableBalance, 9399.70)) return 4;
    if (ledger.applyFill(makeFill("L-CLOSE", false, 0.01, 60900.0, 0.3045, 2)) != research::LedgerResult::Applied) return 5;
    const auto& closed = ledger.snapshot();
    if (!closeTo(closed.realizedTradingPnL, 9.0) ||
        !closeTo(closed.totalTradingFees, 0.6045) ||
        !closeTo(closed.walletBalance, 10008.3955) ||
        !closeTo(closed.equity, 10008.3955) ||
        !closeTo(closed.signedPositionQty, 0.0)) return 6;
    return 0;
}

int testShortRoundTrip() {
    research::ResearchAccountLedger ledger(10000.0);
    if (ledger.applyFill(makeFill("S-OPEN", false, 0.01, 60000.0, 0.30)) != research::LedgerResult::Applied) return 1;
    if (!ledger.markToMarket(59000.0)) return 2;
    if (!closeTo(ledger.snapshot().walletBalance, 9999.70) ||
        !closeTo(ledger.snapshot().unrealizedPnL, 10.0) ||
        !closeTo(ledger.snapshot().equity, 10009.70) ||
        !closeTo(ledger.snapshot().initialMargin, 590.0)) return 3;
    if (ledger.applyFill(makeFill("S-CLOSE", true, 0.01, 59100.0, 0.2955, 2)) != research::LedgerResult::Applied) return 4;
    if (!closeTo(ledger.snapshot().realizedTradingPnL, 9.0) ||
        !closeTo(ledger.snapshot().totalTradingFees, 0.5955) ||
        !closeTo(ledger.snapshot().equity, 10008.4045) ||
        !closeTo(ledger.snapshot().signedPositionQty, 0.0)) return 5;
    return 0;
}

int testPartialCloseAndReversal() {
    research::ResearchAccountLedger ledger(10000.0);
    ledger.applyFill(makeFill("P-OPEN", true, 0.02, 60000.0, 0.0));
    ledger.applyFill(makeFill("P-CLOSE", false, 0.005, 61000.0, 0.0, 2));
    if (!closeTo(ledger.snapshot().realizedTradingPnL, 5.0) ||
        !closeTo(ledger.snapshot().signedPositionQty, 0.015) ||
        !closeTo(ledger.snapshot().averageEntryPrice, 60000.0)) return 1;
    ledger.markToMarket(61000.0);
    if (!closeTo(ledger.snapshot().unrealizedPnL, 15.0)) return 2;
    ledger.applyFill(makeFill("P-REVERSE", false, 0.02, 59000.0, 0.0, 3));
    if (!closeTo(ledger.snapshot().realizedTradingPnL, -10.0) ||
        !closeTo(ledger.snapshot().signedPositionQty, -0.005) ||
        !closeTo(ledger.snapshot().averageEntryPrice, 59000.0) ||
        !closeTo(ledger.snapshot().unrealizedPnL, -10.0)) return 3;
    return 0;
}

int testDuplicateFill() {
    research::ResearchAccountLedger ledger(10000.0);
    const auto f = makeFill("DUP-1", true, 0.01, 60000.0, 0.30);
    if (ledger.applyFill(f) != research::LedgerResult::Applied) return 1;
    const auto before = ledger.snapshot();
    if (ledger.applyFill(f) != research::LedgerResult::Duplicate) return 2;
    const auto& after = ledger.snapshot();
    if (!closeTo(after.walletBalance, before.walletBalance) ||
        !closeTo(after.signedPositionQty, before.signedPositionQty) ||
        !closeTo(after.totalTradingFees, before.totalTradingFees) ||
        !closeTo(after.realizedTradingPnL, before.realizedTradingPnL)) return 3;
    return 0;
}

int testFundingAndDeduplication() {
    research::ResearchAccountLedger longs(10000.0);
    longs.applyFill(makeFill("F-LONG", true, 0.01, 60000.0, 0.0));
    research::ResearchFundingEvent event{"funding-1", 1000, 0.0001};
    if (longs.applyFunding(event) != research::LedgerResult::Applied ||
        !closeTo(longs.snapshot().cumulativeFunding, -0.06)) return 1;
    const double wallet = longs.snapshot().walletBalance;
    if (longs.applyFunding(event) != research::LedgerResult::Duplicate ||
        !closeTo(longs.snapshot().walletBalance, wallet)) return 2;
    if (longs.applyFunding({"other-id-same-time", 1000, 0.0001}) != research::LedgerResult::Duplicate) return 3;

    research::ResearchAccountLedger shorts(10000.0);
    shorts.applyFill(makeFill("F-SHORT", false, 0.01, 60000.0, 0.0));
    if (shorts.applyFunding({"funding-short", 1000, 0.0001}) != research::LedgerResult::Applied ||
        !closeTo(shorts.snapshot().cumulativeFunding, 0.06)) return 4;
    return 0;
}

int testLiquidationEquity() {
    research::ResearchAccountLedger ledger(10000.0);
    ledger.applyFill(makeFill("LIQ-OPEN", true, 0.01, 60000.0, 0.30));
    ledger.markToMarket(61000.0);
    const auto& s = ledger.snapshot();
    const double adverseMove = 61000.0 * 2.0 / 10000.0;
    const double closePrice = 61000.0 - adverseMove;
    const double closeFee = 0.01 * closePrice * 0.0005;
    const double expected = s.equity - 0.01 * adverseMove - closeFee;
    if (!closeTo(s.liquidationEquity, expected) ||
        !(s.liquidationEquity < s.equity)) return 1;
    return 0;
}

int testExposureAndStopRiskLimits() {
    research::ResearchAccountLedger ledger(10000.0);
    if (ledger.checkOrderRisk(0.01, 60000.0, 59000.0) !=
        research::RiskCheckResult::Approved) return 1;
    if (ledger.checkOrderRisk(0.10, 60000.0, 59000.0) !=
        research::RiskCheckResult::StopRiskLimit) return 2;
    if (ledger.checkOrderRisk(0.20, 60000.0, 59000.0) !=
        research::RiskCheckResult::ExposureLimit) return 3;
    if (ledger.checkOrderRisk(0.01, 60000.0, 61000.0) !=
        research::RiskCheckResult::InvalidInput) return 4;
    return 0;
}

int testRiskModes() {
    research::ResearchAccountLedger ledger(10000.0);
    if (ledger.applyFill(makeFill("MODE-OPEN", true, 0.10, 60000.0, 0.30)) !=
        research::LedgerResult::Applied) return 1;

    ledger.setRiskMode(research::RiskMode::ReduceOnly);
    if (ledger.checkOrderRisk(-0.05, 60000.0, 59000.0) !=
        research::RiskCheckResult::Approved) return 2;
    if (ledger.checkOrderRisk(0.01, 60000.0, 59000.0) !=
        research::RiskCheckResult::ReduceOnlyViolation) return 3;

    ledger.setRiskMode(research::RiskMode::Liquidating);
    if (ledger.checkOrderRisk(-0.10, 60000.0, 59000.0) !=
        research::RiskCheckResult::Approved) return 4;
    if (ledger.checkOrderRisk(-0.11, 60000.0, 59000.0) !=
        research::RiskCheckResult::ReduceOnlyViolation) return 5;

    ledger.setRiskMode(research::RiskMode::Paused);
    if (ledger.checkOrderRisk(-0.05, 60000.0, 59000.0) !=
        research::RiskCheckResult::TradingPaused) return 6;
    ledger.setRiskMode(research::RiskMode::Halted);
    if (ledger.checkOrderRisk(-0.05, 60000.0, 59000.0) !=
        research::RiskCheckResult::TradingPaused) return 7;
    return 0;
}


int testAutomaticMarginRiskEscalation() {
    research::ResearchAccountLedger ledger(10000.0);
    if (ledger.applyFill(makeFill("MARGIN-SHORT", false, 0.10, 60000.0, 0.30)) !=
        research::LedgerResult::Applied) return 1;
    if (ledger.riskMode() != research::RiskMode::Active) return 2;

    // Adverse move makes initial margin exceed equity: only reduce-only orders remain.
    if (!ledger.markToMarket(100000.0)) return 3;
    if (ledger.riskMode() != research::RiskMode::ReduceOnly) return 4;
    if (ledger.checkOrderRisk(-0.01, 100000.0, 110000.0) !=
        research::RiskCheckResult::ReduceOnlyViolation) return 5;
    if (ledger.checkOrderRisk(0.05, 100000.0, 110000.0) !=
        research::RiskCheckResult::Approved) return 6;

    // A further adverse move breaches maintenance margin and escalates to liquidation.
    if (!ledger.markToMarket(160000.0)) return 7;
    if (ledger.riskMode() != research::RiskMode::Liquidating) return 8;
    if (ledger.checkOrderRisk(-0.01, 160000.0, 170000.0) !=
        research::RiskCheckResult::ReduceOnlyViolation) return 9;
    if (ledger.checkOrderRisk(0.05, 160000.0, 170000.0) !=
        research::RiskCheckResult::Approved) return 10;
    return 0;
}

int testRiskModeRecoveryRequiresHealthyMargin() {
    research::ResearchAccountLedger ledger(10000.0);
    if (ledger.applyFill(makeFill("RECOVERY-SHORT", false, 0.10, 60000.0, 0.30)) !=
        research::LedgerResult::Applied) return 1;

    if (!ledger.markToMarket(100000.0) ||
        ledger.riskMode() != research::RiskMode::ReduceOnly) return 2;
    if (ledger.setRiskMode(research::RiskMode::Active)) return 3;
    if (ledger.riskMode() != research::RiskMode::ReduceOnly) return 4;

    // Favorable recovery alone does not silently clear the restrictive mode.
    if (!ledger.markToMarket(50000.0) ||
        ledger.riskMode() != research::RiskMode::ReduceOnly) return 5;
    if (!ledger.setRiskMode(research::RiskMode::Active)) return 6;
    if (ledger.riskMode() != research::RiskMode::Active) return 7;

    // The same guard also applies after liquidation mode has been entered.
    if (!ledger.markToMarket(160000.0) ||
        ledger.riskMode() != research::RiskMode::Liquidating) return 8;
    if (ledger.setRiskMode(research::RiskMode::Active)) return 9;
    if (!ledger.markToMarket(50000.0)) return 10;
    if (!ledger.setRiskMode(research::RiskMode::Active)) return 11;
    return 0;
}

int testLiquidationExecutionAndDeduplication() {
    research::ResearchAccountLedger ledger(10000.0);
    if (ledger.applyFill(makeFill("FORCE-SHORT", false, 0.10, 60000.0, 0.30)) !=
        research::LedgerResult::Applied) return 1;
    if (!ledger.markToMarket(160000.0) ||
        ledger.riskMode() != research::RiskMode::Liquidating) return 2;

    const auto before = ledger.snapshot();
    const double expectedFillPrice = 160000.0 * 1.0002;
    const double expectedFee = 0.10 * expectedFillPrice * 0.0005;
    const double expectedRealized = 0.10 * (60000.0 - expectedFillPrice);
    if (ledger.executeLiquidation("liq-event-1", 2000) !=
        research::LedgerResult::Applied) return 3;

    const auto& after = ledger.snapshot();
    if (!closeTo(after.signedPositionQty, 0.0) ||
        !closeTo(after.averageEntryPrice, 0.0) ||
        !closeTo(after.realizedTradingPnL, expectedRealized) ||
        !closeTo(after.totalTradingFees, 0.30 + expectedFee) ||
        !closeTo(after.walletBalance,
                 before.walletBalance + expectedRealized - expectedFee) ||
        !closeTo(after.equity, after.walletBalance) ||
        ledger.riskMode() != research::RiskMode::Liquidating) return 4;

    const double walletAfterLiquidation = after.walletBalance;
    if (ledger.executeLiquidation("liq-event-1", 2000) !=
        research::LedgerResult::Duplicate) return 5;
    if (!closeTo(ledger.snapshot().walletBalance, walletAfterLiquidation)) return 6;
    if (ledger.executeLiquidation("liq-event-2", 2001) !=
        research::LedgerResult::InvalidInput) return 7;
    return 0;
}

int testLongLiquidationExecution() {
    research::ResearchAccountLedger ledger(10000.0);
    if (ledger.applyFill(makeFill("FORCE-LONG", true, 1.00, 60000.0, 0.30)) !=
        research::LedgerResult::Applied) return 1;
    if (!ledger.markToMarket(10000.0) ||
        ledger.riskMode() != research::RiskMode::Liquidating) return 2;

    const double expectedFillPrice = 10000.0 * 0.9998;
    const double expectedFee = 1.00 * expectedFillPrice * 0.0005;
    const double expectedRealized = 1.00 * (expectedFillPrice - 60000.0);
    if (ledger.executeLiquidation("liq-long-1", 3000) !=
        research::LedgerResult::Applied) return 3;
    const auto& after = ledger.snapshot();
    if (!closeTo(after.signedPositionQty, 0.0) ||
        !closeTo(after.realizedTradingPnL, expectedRealized) ||
        !closeTo(after.totalTradingFees, 0.30 + expectedFee) ||
        !closeTo(after.walletBalance, 10000.0 + expectedRealized - 0.30 - expectedFee))
        return 4;
    return 0;
}

int testLiquidationConfigRejectsNonPositiveClosePrice() {
    research::ResearchLedgerConfig badConfig;
    badConfig.closeSlippageBps = 10000.0;
    research::ResearchAccountLedger invalid(10000.0, badConfig);
    if (invalid.valid()) return 1;

    badConfig.closeSlippageBps = 9999.0;
    research::ResearchAccountLedger validNearLimit(10000.0, badConfig);
    if (!validNearLimit.valid()) return 2;
    return 0;
}

int testFillDoesNotOverwriteMarkPrice() {
    research::ResearchAccountLedger ledger(10000.0);
    if (ledger.applyFill(makeFill("MARK-OPEN", true, 0.01, 60000.0, 0.30, 1)) !=
        research::LedgerResult::Applied) return 1;
    if (!closeTo(ledger.snapshot().markPrice, 60000.0)) return 2;

    if (!ledger.markToMarket(61000.0)) return 3;
    if (ledger.applyFill(makeFill("MARK-ADD", true, 0.01, 62000.0, 0.31, 2)) !=
        research::LedgerResult::Applied) return 4;

    const auto& state = ledger.snapshot();
    if (!closeTo(state.markPrice, 61000.0)) return 5;
    if (!closeTo(state.signedPositionQty, 0.02)) return 6;
    if (!closeTo(state.averageEntryPrice, 61000.0)) return 7;
    if (!closeTo(state.unrealizedPnL, 0.0)) return 8;
    if (!closeTo(state.grossNotional, 1220.0)) return 9;
    return 0;
}

int testGapThroughMaintenanceAndNegativeWallet() {
    research::ResearchAccountLedger ledger(10000.0);
    if (ledger.applyFill(makeFill("GAP-LONG-OPEN", true, 1.0, 60000.0, 3.0, 1)) !=
        research::LedgerResult::Applied) return 1;

    // A discontinuous gap moves equity below zero before the next simulated action.
    if (!ledger.markToMarket(50000.0)) return 2;
    const auto& breached = ledger.snapshot();
    if (ledger.riskMode() != research::RiskMode::Liquidating ||
        !(breached.equity < 0.0) ||
        !(breached.equity < breached.maintenanceMargin)) return 3;

    const double expectedFill = 50000.0 * 0.9998;
    const double expectedFee = expectedFill * 0.0005;
    const double expectedRealized = expectedFill - 60000.0;
    if (ledger.executeLiquidation("gap-long-liquidation", 2000) !=
        research::LedgerResult::Applied) return 4;

    const auto& liquidated = ledger.snapshot();
    if (!closeTo(liquidated.signedPositionQty, 0.0) ||
        !closeTo(liquidated.realizedTradingPnL, expectedRealized) ||
        !closeTo(liquidated.walletBalance,
                 10000.0 - 3.0 + expectedRealized - expectedFee) ||
        !(liquidated.walletBalance < 0.0) ||
        !closeTo(liquidated.equity, liquidated.walletBalance) ||
        ledger.riskMode() != research::RiskMode::Liquidating) return 5;
    return 0;
}

int testFillRejectsOverflowWithoutMutation() {
    research::ResearchAccountLedger ledger(10000.0);
    const auto before = ledger.snapshot();
    const auto result = ledger.applyFill(
        makeFill("FILL-OVERFLOW", true, 1e307, 1e300, 0.0, 10));
    if (result != research::LedgerResult::InvalidInput) return 1;

    const auto& after = ledger.snapshot();
    if (!closeTo(after.walletBalance, before.walletBalance) ||
        !closeTo(after.signedPositionQty, before.signedPositionQty) ||
        !closeTo(after.averageEntryPrice, before.averageEntryPrice) ||
        !closeTo(after.markPrice, before.markPrice) ||
        !closeTo(after.equity, before.equity)) return 2;

    // A rejected event must not consume its ID or advance event time.
    if (ledger.applyFill(makeFill("FILL-OVERFLOW", true, 0.01, 60000.0, 0.0, 1)) !=
        research::LedgerResult::Applied) return 3;
    return 0;
}

int testFundingRejectsDerivedOverflowWithoutMutation() {
    research::ResearchLedgerConfig config;
    config.closeTakerFeeRate = 1.0;
    research::ResearchAccountLedger ledger(7.0e307, config);
    if (!ledger.valid()) return 1;
    if (ledger.applyFill(makeFill("FUNDING-OVERFLOW-OPEN", true,
                                  1.0, 1.0e308, 0.0, 1)) !=
        research::LedgerResult::Applied) return 2;

    const auto before = ledger.snapshot();
    const auto result = ledger.applyFunding({"FUNDING-DERIVED-OVERFLOW", 2, 1.7});
    if (result != research::LedgerResult::InvalidInput) return 3;

    const auto& after = ledger.snapshot();
    if (!closeTo(after.walletBalance, before.walletBalance) ||
        !closeTo(after.cumulativeFunding, before.cumulativeFunding) ||
        !closeTo(after.equity, before.equity) ||
        !closeTo(after.availableBalance, before.availableBalance) ||
        !closeTo(after.liquidationEquity, before.liquidationEquity)) return 4;

    // A rejected event must not consume its ID or advance event time.
    return ledger.applyFunding({"FUNDING-DERIVED-OVERFLOW", 1, 0.0}) ==
        research::LedgerResult::Applied ? 0 : 5;
}

int testMarkToMarketRejectsOverflowWithoutMutation() {
    research::ResearchAccountLedger ledger(10000.0);
    if (ledger.applyFill(makeFill("OVERFLOW-OPEN", true, 1e300, 1.0, 0.0, 1)) !=
        research::LedgerResult::Applied) return 1;
    const auto before = ledger.snapshot();

    if (ledger.markToMarket(1e100)) return 2;
    const auto& after = ledger.snapshot();
    if (!closeTo(after.markPrice, before.markPrice) ||
        !closeTo(after.walletBalance, before.walletBalance) ||
        !closeTo(after.signedPositionQty, before.signedPositionQty) ||
        !closeTo(after.equity, before.equity)) return 3;
    return 0;
}

int testLedgerRejectsOutOfOrderEvents() {
    research::ResearchAccountLedger ledger(10000.0);
    if (ledger.applyFill(makeFill("TIME-OPEN", true, 0.01, 60000.0, 0.0, 2000)) !=
        research::LedgerResult::Applied) return 1;

    const double walletBefore = ledger.snapshot().walletBalance;
    if (ledger.applyFunding({"TIME-OLD-FUNDING", 1000, 0.0001}) !=
        research::LedgerResult::InvalidInput) return 2;
    if (!closeTo(ledger.snapshot().walletBalance, walletBefore)) return 3;

    if (ledger.applyFill(makeFill("TIME-OLD-FILL", false, 0.001, 61000.0, 0.0, 1500)) !=
        research::LedgerResult::InvalidInput) return 4;
    if (!closeTo(ledger.snapshot().signedPositionQty, 0.01)) return 5;
    return 0;
}

int testOrderRiskRejectsOverflow() {
    research::ResearchAccountLedger ledger(10000.0);
    const auto result = ledger.checkOrderRisk(1e308, 1e308, 1e307);
    if (result != research::RiskCheckResult::ExposureLimit) return 1;

    // Two individually finite quantities can overflow when combined.
    research::ResearchAccountLedger largeLedger(1.0e308);
    if (largeLedger.applyFill(makeFill("LARGE-BASE", true,
                                       1.0e308, 1.0e-308, 0.0, 1)) !=
        research::LedgerResult::Applied) return 2;
    const auto quantityOverflow =
        largeLedger.checkOrderRisk(1.0e308, 1.0, 0.5);
    if (quantityOverflow != research::RiskCheckResult::InvalidInput) return 3;
    return 0;
}

int testValidationAndSymbolScope() {
    research::ResearchAccountLedger ledger(10000.0);
    if (ledger.applyFill(makeFill("", true, 0.01, 60000.0, 0.0)) != research::LedgerResult::InvalidInput) return 1;
    if (ledger.applyFill(makeFill("BAD-QTY", true, -0.01, 60000.0, 0.0)) != research::LedgerResult::InvalidInput) return 2;
    auto other = makeFill("OTHER-SYMBOL", true, 0.01, 60000.0, 0.0);
    other.symbol = "ETHUSDT";
    if (ledger.applyFill(other) != research::LedgerResult::UnsupportedSymbol) return 3;
    research::ResearchLedgerConfig badConfig;
    badConfig.maxLeverage = 1.01;
    if (research::ResearchAccountLedger invalid(10000.0, badConfig); invalid.valid()) return 4;
    return 0;
}
}

int main() {
    const struct { const char* name; int (*run)(); } tests[] = {
        {"long round trip", testLongRoundTrip},
        {"short round trip", testShortRoundTrip},
        {"partial close and reversal", testPartialCloseAndReversal},
        {"duplicate fill", testDuplicateFill},
        {"funding and deduplication", testFundingAndDeduplication},
        {"liquidation equity", testLiquidationEquity},
        {"exposure and stop risk limits", testExposureAndStopRiskLimits},
        {"risk modes", testRiskModes},
        {"automatic margin risk escalation", testAutomaticMarginRiskEscalation},
        {"risk mode recovery requires healthy margin", testRiskModeRecoveryRequiresHealthyMargin},
        {"liquidation execution and deduplication", testLiquidationExecutionAndDeduplication},
        {"long liquidation execution", testLongLiquidationExecution},
        {"liquidation config rejects non-positive close price", testLiquidationConfigRejectsNonPositiveClosePrice},
        {"fill does not overwrite mark price", testFillDoesNotOverwriteMarkPrice},
        {"gap through maintenance and negative wallet", testGapThroughMaintenanceAndNegativeWallet},
        {"fill rejects overflow without mutation", testFillRejectsOverflowWithoutMutation},
        {"funding rejects derived overflow without mutation", testFundingRejectsDerivedOverflowWithoutMutation},
        {"mark to market rejects overflow without mutation", testMarkToMarketRejectsOverflowWithoutMutation},
        {"ledger rejects out-of-order events", testLedgerRejectsOutOfOrderEvents},
        {"order risk rejects overflow", testOrderRiskRejectsOverflow},
        {"validation and symbol scope", testValidationAndSymbolScope}
    };
    for (const auto& test : tests) {
        const int result = test.run();
        if (result != 0) {
            std::cerr << test.name << " failed: " << result << '\n';
            return result;
        }
    }
    std::cout << "research account ledger tests passed\n";
    return 0;
}
