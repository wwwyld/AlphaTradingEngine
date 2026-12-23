#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace research {

// Binance USD-M maintenance-margin tiers are piecewise linear:
// maintenance = notional * rate - cumulative amount.
// Tiers must be sourced/versioned by the caller; there is intentionally no
// fabricated default bracket in this model.
struct CrossMarginBracket {
    double notionalFloor = 0.0;
    double notionalCap = 0.0; // exclusive; zero means unbounded
    double maintenanceMarginRate = 0.0;
    double maintenanceAmount = 0.0;
};


struct CrossMarginEntrySizing {
    bool valid = false;
    double targetNotional = 0.0;
    double approvedNotional = 0.0;
    double quantity = 0.0;
    double initialMargin = 0.0;
    double entryFee = 0.0;
    double actualLeverage = 0.0;
};

// Target notional is equity * requested leverage. Entry commission is reserved
// before filling; actualLeverage is measured against post-fee account equity,
// so the account can still achieve the requested leverage without overdrawing.
inline CrossMarginEntrySizing sizeCrossMarginEntry(
    double walletBalance, double referencePrice, double targetLeverage,
    double takerFeeRate) {
    CrossMarginEntrySizing out;
    const double values[] = {walletBalance, referencePrice, targetLeverage, takerFeeRate};
    for (double v : values) if (!std::isfinite(v)) return out;
    if (walletBalance <= 0.0 || referencePrice <= 0.0 ||
        targetLeverage <= 1.0 || takerFeeRate < 0.0 ||
        (1.0 / targetLeverage + takerFeeRate) <= 0.0) return out;
    out.targetNotional = walletBalance * targetLeverage;
    const double maxAffordableNotional =
        walletBalance / (1.0 / targetLeverage + takerFeeRate);
    out.approvedNotional = std::min(out.targetNotional, maxAffordableNotional);
    out.quantity = out.approvedNotional / referencePrice;
    out.initialMargin = out.approvedNotional / targetLeverage;
    out.entryFee = out.approvedNotional * takerFeeRate;
    const double postFeeEquity = walletBalance - out.entryFee;
    out.actualLeverage = postFeeEquity > 0.0
        ? out.approvedNotional / postFeeEquity : 0.0;
    out.valid = out.quantity > 0.0 &&
        out.initialMargin + out.entryFee <= walletBalance + 1e-8;
    return out;
}

struct CrossMarginPosition {
    double quantity = 0.0;
    double entryPrice = 0.0;
    double markPrice = 0.0;
    double leverage = 5.0;
    bool isShort = true;
};

struct CrossMarginAccount {
    // Wallet balance after realized PnL, fees and settled funding.
    double walletBalance = 0.0;
    std::vector<CrossMarginPosition> positions;
};

struct CrossMarginSnapshot {
    bool valid = false;
    double walletBalance = 0.0;
    double unrealizedPnl = 0.0;
    double marginBalance = 0.0;
    double grossNotional = 0.0;
    double initialMargin = 0.0;
    double maintenanceMargin = 0.0;
    double availableBalance = 0.0;
    double marginRatio = 0.0;
    double liquidationPrice = 0.0; // one-position short only; zero otherwise
    bool liquidationTriggered = false;
};

inline bool validCrossMarginBrackets(const std::vector<CrossMarginBracket>& brackets) {
    if (brackets.empty()) return false;
    double expectedFloor = 0.0;
    for (std::size_t i = 0; i < brackets.size(); ++i) {
        const auto& b = brackets[i];
        if (!std::isfinite(b.notionalFloor) || !std::isfinite(b.notionalCap) ||
            !std::isfinite(b.maintenanceMarginRate) ||
            !std::isfinite(b.maintenanceAmount) ||
            b.notionalFloor != expectedFloor || b.notionalFloor < 0.0 ||
            b.maintenanceMarginRate <= 0.0 || b.maintenanceMarginRate >= 1.0 ||
            b.maintenanceAmount < 0.0 ||
            (b.notionalCap > 0.0 && b.notionalCap <= b.notionalFloor) ||
            (i + 1 < brackets.size() && b.notionalCap <= 0.0) ||
            (i + 1 < brackets.size() &&
             std::abs(b.notionalCap - brackets[i + 1].notionalFloor) > 1e-8))
            return false;
        expectedFloor = b.notionalCap;
    }
    // A finite final cap is allowed. Exposure above the published final tier
    // fails closed instead of extrapolating an undocumented maintenance rate.
    return true;
}

inline const CrossMarginBracket* crossMarginBracketFor(
    const std::vector<CrossMarginBracket>& brackets, double notional) {
    if (!validCrossMarginBrackets(brackets) ||
        !std::isfinite(notional) || notional < 0.0) return nullptr;
    for (const auto& b : brackets)
        if (notional >= b.notionalFloor &&
            (b.notionalCap == 0.0 || notional < b.notionalCap)) return &b;
    return nullptr;
}

inline double crossMaintenanceMargin(
    const std::vector<CrossMarginBracket>& brackets, double notional) {
    const auto* b = crossMarginBracketFor(brackets, notional);
    if (!b) return -1.0;
    return std::max(0.0, notional * b->maintenanceMarginRate - b->maintenanceAmount);
}

// This first implementation deliberately supports a single BTCUSDT short,
// matching G9's no-pyramiding trend sleeve. It fails closed for multi-position
// accounts rather than pretending to model cross-symbol collateral interactions.

inline double crossShortLiquidationPrice(
    double walletBalance, double quantity, double entryPrice,
    const std::vector<CrossMarginBracket>& brackets) {
    if (!std::isfinite(walletBalance) || !std::isfinite(quantity) ||
        !std::isfinite(entryPrice) || walletBalance <= 0.0 ||
        quantity <= 0.0 || entryPrice <= 0.0 ||
        !validCrossMarginBrackets(brackets)) return -1.0;
    // Solve the liquidation equation independently in each tier, then retain
    // only the solution whose resulting notional belongs to that same tier.
    for (const auto& b : brackets) {
        const double denominator = quantity * (1.0 + b.maintenanceMarginRate);
        const double candidate = (walletBalance + quantity * entryPrice +
                                  b.maintenanceAmount) / denominator;
        const double notional = quantity * candidate;
        if (candidate > 0.0 && notional >= b.notionalFloor &&
            (b.notionalCap == 0.0 || notional < b.notionalCap))
            return candidate;
    }
    return -1.0;
}

inline CrossMarginSnapshot evaluateSingleShortCrossMargin(
    const CrossMarginAccount& account,
    const std::vector<CrossMarginBracket>& brackets) {
    CrossMarginSnapshot out;
    if (!std::isfinite(account.walletBalance) || account.walletBalance <= 0.0 ||
        account.positions.size() != 1 || !validCrossMarginBrackets(brackets))
        return out;
    const auto& p = account.positions.front();
    const double values[] = {p.quantity, p.entryPrice, p.markPrice, p.leverage};
    for (double v : values) if (!std::isfinite(v)) return out;
    if (!p.isShort || p.quantity <= 0.0 || p.entryPrice <= 0.0 ||
        p.markPrice <= 0.0 || p.leverage <= 1.0) return out;

    out.walletBalance = account.walletBalance;
    out.grossNotional = p.quantity * p.markPrice;
    out.unrealizedPnl = p.quantity * (p.entryPrice - p.markPrice);
    out.marginBalance = out.walletBalance + out.unrealizedPnl;
    out.initialMargin = out.grossNotional / p.leverage;
    out.maintenanceMargin = crossMaintenanceMargin(brackets, out.grossNotional);
    if (out.maintenanceMargin < 0.0) return CrossMarginSnapshot{};
    out.availableBalance = out.marginBalance - out.initialMargin;
    out.marginRatio = out.marginBalance > 0.0
        ? out.maintenanceMargin / out.marginBalance
        : std::numeric_limits<double>::infinity();

    out.liquidationPrice = crossShortLiquidationPrice(
        out.walletBalance, p.quantity, p.entryPrice, brackets);
    if (!(out.liquidationPrice > 0.0)) return CrossMarginSnapshot{};
    out.liquidationTriggered = out.marginBalance <= out.maintenanceMargin;
    out.valid = std::isfinite(out.marginBalance) &&
        std::isfinite(out.initialMargin) && std::isfinite(out.maintenanceMargin) &&
        std::isfinite(out.availableBalance) && std::isfinite(out.liquidationPrice) &&
        out.liquidationPrice > 0.0;
    return out;
}

} // namespace research
