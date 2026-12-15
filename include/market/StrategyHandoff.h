#pragma once

#include "market/MarketRegime.h"

namespace market {

enum class StrategyId {
    None,
    Range,
    Breakout,
    TrendLong,
    Defensive,
    TrendShort,
    Reversal
};

inline StrategyId strategyForRegime(Regime regime) {
    switch (regime) {
    case Regime::Accumulation: return StrategyId::Range;
    case Regime::MarkupInitiation: return StrategyId::Breakout;
    case Regime::Markup: return StrategyId::TrendLong;
    case Regime::Distribution: return StrategyId::Defensive;
    case Regime::Markdown: return StrategyId::TrendShort;
    case Regime::Capitulation: return StrategyId::Reversal;
    case Regime::Unknown: default: return StrategyId::None;
    }
}

enum class HandoffStatus {
    Stable,
    DrainingOldStrategy,
    WaitingForOrderReconciliation,
    WaitingForFlatPosition,
    Activated,
    BlockedByRisk
};

struct HandoffContext {
    bool riskHalted = false;
    bool openOrdersReconciled = false;
    bool positionFlat = true;
    bool existingPositionProtected = false;
};

struct StrategyPermission {
    StrategyId activeStrategy = StrategyId::None;
    StrategyId pendingStrategy = StrategyId::None;
    bool canOpenNewPosition = false;
    bool canManageExistingPosition = false;
    HandoffStatus status = HandoffStatus::Stable;
};

// Coordinates permissions only. Existing PositionManager, RiskManager and
// Execution components remain the authorities for positions, risk and orders.
class StrategyHandoffController {
public:
    explicit StrategyHandoffController(Regime initial = Regime::Unknown)
        : active_(strategyForRegime(initial)) {}

    void request(Regime target) {
        const StrategyId requested = strategyForRegime(target);
        if (requested == active_) {
            pending_ = StrategyId::None;
            return;
        }
        pending_ = requested;
    }

    StrategyPermission evaluate(const HandoffContext& context) {
        StrategyPermission permission;
        permission.activeStrategy = active_;
        permission.pendingStrategy = pending_;
        permission.canManageExistingPosition = active_ != StrategyId::None;

        if (context.riskHalted) {
            permission.status = HandoffStatus::BlockedByRisk;
            return permission;
        }

        if (pending_ == StrategyId::None) {
            permission.canOpenNewPosition = active_ != StrategyId::None;
            permission.status = HandoffStatus::Stable;
            return permission;
        }

        // During handoff the old strategy may protect/manage its existing
        // position, but it loses permission to add exposure immediately.
        if (!context.existingPositionProtected) {
            permission.status = HandoffStatus::DrainingOldStrategy;
            return permission;
        }
        if (!context.openOrdersReconciled) {
            permission.status = HandoffStatus::WaitingForOrderReconciliation;
            return permission;
        }
        // Never let the incoming strategy inherit or reverse an old strategy's
        // position. Wait until the existing position is flat.
        if (!context.positionFlat) {
            permission.status = HandoffStatus::WaitingForFlatPosition;
            return permission;
        }

        active_ = pending_;
        pending_ = StrategyId::None;
        permission.activeStrategy = active_;
        permission.pendingStrategy = StrategyId::None;
        permission.canOpenNewPosition = active_ != StrategyId::None;
        permission.canManageExistingPosition = active_ != StrategyId::None;
        permission.status = HandoffStatus::Activated;
        return permission;
    }

    StrategyId activeStrategy() const { return active_; }
    StrategyId pendingStrategy() const { return pending_; }

private:
    StrategyId active_ = StrategyId::None;
    StrategyId pending_ = StrategyId::None;
};

} // namespace market
