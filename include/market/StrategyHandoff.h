#pragma once
#include "market/MarketRegime.h"
namespace market {
enum class StrategyId { None, TrendLong, TrendShort, Range };
inline StrategyId strategyForRegime(Regime regime) {
    switch (regime) {
    case Regime::Uptrend: return StrategyId::TrendLong;
    case Regime::Downtrend: return StrategyId::TrendShort;
    case Regime::Range: return StrategyId::Range;
    case Regime::Unknown: default: return StrategyId::None;
    }
}
enum class HandoffStatus { Stable, DrainingOldStrategy, WaitingForOrderReconciliation,
    WaitingForFlatPosition, Activated, BlockedByRisk };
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
    bool handoffPending = false;
};
class StrategyHandoffController {
public:
    explicit StrategyHandoffController(Regime initial = Regime::Unknown)
        : active_(strategyForRegime(initial)) {}
    void request(Regime target) {
        const StrategyId requested = strategyForRegime(target);
        if (requested == active_) { pending_ = StrategyId::None; pendingChange_ = false; return; }
        pending_ = requested;
        pendingChange_ = true;
    }
    StrategyPermission evaluate(const HandoffContext& context) {
        StrategyPermission p;
        p.activeStrategy = active_;
        p.pendingStrategy = pending_;
        p.handoffPending = pendingChange_;
        p.canManageExistingPosition = active_ != StrategyId::None;
        if (context.riskHalted) { p.status = HandoffStatus::BlockedByRisk; return p; }
        if (!pendingChange_) {
            p.canOpenNewPosition = active_ != StrategyId::None;
            p.status = HandoffStatus::Stable;
            return p;
        }
        if (!context.positionFlat && !context.existingPositionProtected) {
            p.status = HandoffStatus::DrainingOldStrategy; return p;
        }
        if (!context.openOrdersReconciled) {
            p.status = HandoffStatus::WaitingForOrderReconciliation; return p;
        }
        if (!context.positionFlat) {
            p.status = HandoffStatus::WaitingForFlatPosition; return p;
        }
        active_ = pending_;
        pending_ = StrategyId::None;
        pendingChange_ = false;
        p.handoffPending = false;
        p.activeStrategy = active_;
        p.pendingStrategy = StrategyId::None;
        p.canOpenNewPosition = active_ != StrategyId::None;
        p.canManageExistingPosition = active_ != StrategyId::None;
        p.status = HandoffStatus::Activated;
        return p;
    }
    StrategyId activeStrategy() const { return active_; }
    StrategyId pendingStrategy() const { return pending_; }
private:
    StrategyId active_ = StrategyId::None;
    StrategyId pending_ = StrategyId::None;
    bool pendingChange_ = false;
};
} // namespace market
