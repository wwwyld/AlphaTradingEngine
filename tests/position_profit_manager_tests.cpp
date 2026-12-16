#include "risk/PositionProfitManager.h"

#include <cmath>
#include <iostream>

namespace {
bool near(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) <= eps;
}

int fail(const char* message) {
    std::cerr << message << '\n';
    return 1;
}
}

int main() {
    risk::PositionProfitConfig config;
    risk::PositionProfitManager manager(config);

    risk::PositionProfitInput longPosition;
    longPosition.side = risk::PositionSide::Long;
    longPosition.quantity = 1.0;
    longPosition.entryPrice = 100.0;
    longPosition.markPrice = 100.2;
    longPosition.initialStopPrice = 99.0;
    longPosition.initialRiskAmount = 1.0;
    longPosition.entryFeesPaid = 0.05;
    longPosition.estimatedExitFees = 0.05;
    longPosition.estimatedExitSlippage = 0.02;

    auto r = manager.update(longPosition);
    if (!r.valid || r.action != risk::PositionProfitAction::Hold)
        return fail("long position should wait before net activation");

    // Gross +0.62, estimated costs 0.12 => net +0.50 = 0.5R.
    longPosition.markPrice = 100.62;
    r = manager.update(longPosition);
    if (!r.valid || r.action != risk::PositionProfitAction::TrailingActivated ||
        !r.trailingActive || !near(r.protectiveStopPrice, 100.17))
        return fail("long trailing activation or cost-aware profit floor failed");

    const double firstStop = r.protectiveStopPrice;
    longPosition.markPrice = 101.20;
    r = manager.update(longPosition);
    if (!r.valid || r.action != risk::PositionProfitAction::TrailingUpdated ||
        r.protectiveStopPrice < firstStop ||
        !near(r.bestFavorablePrice, 101.20))
        return fail("long trailing stop did not ratchet upward");

    const double raisedStop = r.protectiveStopPrice;
    longPosition.markPrice = 100.90;
    r = manager.update(longPosition);
    if (!r.valid || r.protectiveStopPrice < raisedStop)
        return fail("long trailing stop moved backward on pullback");

    longPosition.markPrice = raisedStop - 0.01;
    r = manager.update(longPosition);
    if (!r.valid || r.action != risk::PositionProfitAction::TrailingExit)
        return fail("long trailing exit was not triggered");

    risk::PositionProfitManager shortManager(config);
    risk::PositionProfitInput shortPosition;
    shortPosition.side = risk::PositionSide::Short;
    shortPosition.quantity = 1.0;
    shortPosition.entryPrice = 100.0;
    shortPosition.markPrice = 100.2;
    shortPosition.initialStopPrice = 101.0;
    shortPosition.initialRiskAmount = 1.0;
    shortPosition.entryFeesPaid = 0.05;
    shortPosition.estimatedExitFees = 0.05;
    shortPosition.estimatedExitSlippage = 0.02;

    r = shortManager.update(shortPosition);
    if (!r.valid || r.action != risk::PositionProfitAction::Hold)
        return fail("short position should wait before net activation");

    shortPosition.markPrice = 99.38;
    r = shortManager.update(shortPosition);
    if (!r.valid || r.action != risk::PositionProfitAction::TrailingActivated ||
        !near(r.protectiveStopPrice, 99.83))
        return fail("short trailing activation or cost-aware profit floor failed");

    const double shortFirstStop = r.protectiveStopPrice;
    shortPosition.markPrice = 98.80;
    r = shortManager.update(shortPosition);
    if (!r.valid || r.action != risk::PositionProfitAction::TrailingUpdated ||
        r.protectiveStopPrice > shortFirstStop ||
        !near(r.bestFavorablePrice, 98.80))
        return fail("short trailing stop did not ratchet downward");

    const double shortRaisedStop = r.protectiveStopPrice;
    shortPosition.markPrice = 99.10;
    r = shortManager.update(shortPosition);
    if (!r.valid || r.protectiveStopPrice > shortRaisedStop)
        return fail("short trailing stop moved backward on rebound");

    shortPosition.markPrice = shortRaisedStop + 0.01;
    r = shortManager.update(shortPosition);
    if (!r.valid || r.action != risk::PositionProfitAction::TrailingExit)
        return fail("short trailing exit was not triggered");

    risk::PositionProfitManager riskStopManager(config);
    longPosition.markPrice = 98.99;
    r = riskStopManager.update(longPosition);
    if (!r.valid || r.action != risk::PositionProfitAction::InitialRiskExit)
        return fail("initial risk stop must remain active before profit activation");

    risk::PositionProfitManager expensiveManager(config);
    longPosition.markPrice = 100.20;
    longPosition.entryFeesPaid = 0.20;
    longPosition.estimatedExitFees = 0.20;
    longPosition.estimatedExitSlippage = 0.10;
    r = expensiveManager.update(longPosition);
    if (!r.valid || r.action != risk::PositionProfitAction::Hold)
        return fail("fees and slippage must prevent premature activation");

    auto checkpoint = manager.checkpoint();
    risk::PositionProfitManager restored(config);
    if (!restored.restore(checkpoint))
        return fail("valid trailing checkpoint restore failed");
    auto restoredCheckpoint = restored.checkpoint();
    if (!restoredCheckpoint.trailingActive ||
        !near(restoredCheckpoint.bestFavorablePrice, checkpoint.bestFavorablePrice) ||
        !near(restoredCheckpoint.protectiveStopPrice, checkpoint.protectiveStopPrice))
        return fail("trailing checkpoint state was not preserved");

    checkpoint.protectiveStopPrice = -1.0;
    if (restored.restore(checkpoint))
        return fail("invalid checkpoint must be rejected");

    risk::PositionProfitConfig invalidConfig;
    invalidConfig.minimumLockedProfitR = invalidConfig.activationR;
    risk::PositionProfitManager invalidManager(invalidConfig);
    longPosition.markPrice = 100.20;
    longPosition.entryFeesPaid = 0.05;
    longPosition.estimatedExitFees = 0.05;
    longPosition.estimatedExitSlippage = 0.02;
    r = invalidManager.update(longPosition);
    if (r.valid || r.action != risk::PositionProfitAction::InvalidInput)
        return fail("invalid configuration must fail closed");

    std::cout << "position profit manager tests passed\n";
    return 0;
}
