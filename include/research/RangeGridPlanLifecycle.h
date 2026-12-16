#pragma once

#include "research/DynamicRangeGrid.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace research {

enum class RangeGridLifecycleEventType {
    OrderPlaced, OrderCancelled, PositionOpened, PositionClosed,
    PlanUpdated, RangeDeactivated, UpdateRejected
};

struct RangeGridLifecycleEvent {
    RangeGridLifecycleEventType type = RangeGridLifecycleEventType::PlanUpdated;
    std::uint64_t orderId = 0;
    std::size_t barIndex = 0;
    std::int64_t timestampMs = 0;
    RangeGridLevelCandidate level;
};

struct RangeGridLifecycleOrder {
    std::uint64_t id = 0;
    RangeGridLevelCandidate level;
    bool pending = true;
    bool positionOpen = false;
    bool rearmAllowed = true;
};

// Reconciles successive H1-derived plans without resetting filled inventory.
// This component owns order/position identity only; the execution simulator
// remains responsible for fills, fees, funding, stops, targets and equity.
class RangeGridPlanLifecycle {
public:
    struct UpdateResult {
        bool accepted = false;
        bool mustUnwindOpenPositions = false;
        std::vector<RangeGridLifecycleEvent> events;
    };

    UpdateResult update(const RangeGridPlan& plan, bool rangeActive,
                        std::size_t barIndex, std::int64_t timestampMs) {
        UpdateResult out;
        if (!rangeActive) {
            for (auto& order : orders_) order.rearmAllowed = false;
            cancelPending(out, barIndex, timestampMs, "range_inactive");
            active_ = false;
            out.mustUnwindOpenPositions = openPositionCount() != 0;
            out.events.push_back({RangeGridLifecycleEventType::RangeDeactivated,
                                  0, barIndex, timestampMs, {}});
            out.accepted = true;
            return out;
        }

        // A new range episode cannot start while prior-episode inventory is
        // still open. The caller must execute and acknowledge its unwind first.
        if (!active_ && openPositionCount() != 0) {
            out.events.push_back({RangeGridLifecycleEventType::UpdateRejected,
                                  0, barIndex, timestampMs, {}});
            out.mustUnwindOpenPositions = true;
            return out;
        }

        const bool usablePlan = plan.eligible && !plan.levels.empty();
        if (!usablePlan) {
            for (auto& order : orders_) order.rearmAllowed = false;
            cancelPending(out, barIndex, timestampMs, "plan_ineligible");
            active_ = true;
            out.events.push_back({RangeGridLifecycleEventType::PlanUpdated,
                                  0, barIndex, timestampMs, {}});
            out.accepted = true;
            return out;
        }

        // Cancel pending orders absent from the new plan. Filled positions
        // are deliberately untouched and remain attached to their original
        // entry/stop/target geometry.
        for (auto& order : orders_) {
            const bool retained = std::any_of(plan.levels.begin(), plan.levels.end(),
                [&](const RangeGridLevelCandidate& level) {
                    return sameLevel(order.level, level);
                });
            // A filled order belongs to the geometry under which it entered.
            // Even when an identical level remains in the revised plan, do not
            // rearm that old order after its position closes; the revised plan
            // receives a fresh order identity for future entries.
            order.rearmAllowed = !order.positionOpen && retained;
            if (order.pending && !retained) {
                order.pending = false;
                out.events.push_back({RangeGridLifecycleEventType::OrderCancelled,
                    order.id, barIndex, timestampMs, order.level});
            }
        }

        for (const auto& level : plan.levels) {
            const bool alreadyTracked = std::any_of(orders_.begin(), orders_.end(),
                [&](const RangeGridLifecycleOrder& order) {
                    return (order.pending || order.positionOpen) &&
                           sameLevel(order.level, level);
                });
            if (alreadyTracked) continue;
            RangeGridLifecycleOrder order;
            order.id = nextId_++;
            order.level = level;
            orders_.push_back(order);
            out.events.push_back({RangeGridLifecycleEventType::OrderPlaced,
                order.id, barIndex, timestampMs, level});
        }
        active_ = true;
        out.events.push_back({RangeGridLifecycleEventType::PlanUpdated,
                              0, barIndex, timestampMs, {}});
        out.accepted = true;
        return out;
    }

    bool markFilled(std::uint64_t orderId, std::size_t barIndex,
                    std::int64_t timestampMs,
                    RangeGridLifecycleEvent* event = nullptr) {
        auto it = find(orderId);
        if (it == orders_.end() || !it->pending) return false;
        it->pending = false;
        it->positionOpen = true;
        if (event) *event = RangeGridLifecycleEvent{RangeGridLifecycleEventType::PositionOpened,
                             orderId, barIndex, timestampMs, it->level};
        return true;
    }

    bool markPositionClosed(std::uint64_t orderId, std::size_t barIndex,
                            std::int64_t timestampMs,
                            RangeGridLifecycleEvent* event = nullptr) {
        auto it = find(orderId);
        if (it == orders_.end() || !it->positionOpen) return false;
        it->positionOpen = false;
        if (event) *event = RangeGridLifecycleEvent{RangeGridLifecycleEventType::PositionClosed,
                             orderId, barIndex, timestampMs, it->level};
        return true;
    }

    bool rearm(std::uint64_t orderId, std::size_t barIndex,
               std::int64_t timestampMs,
               RangeGridLifecycleEvent* event = nullptr) {
        auto it = find(orderId);
        if (it == orders_.end() || it->pending || it->positionOpen ||
            !active_ || !it->rearmAllowed) return false;
        it->pending = true;
        if (event) *event = RangeGridLifecycleEvent{
            RangeGridLifecycleEventType::OrderPlaced,
            orderId, barIndex, timestampMs, it->level};
        return true;
    }

    std::size_t pendingOrderCount() const {
        return static_cast<std::size_t>(std::count_if(orders_.begin(), orders_.end(),
            [](const RangeGridLifecycleOrder& o) { return o.pending; }));
    }

    std::size_t openPositionCount() const {
        return static_cast<std::size_t>(std::count_if(orders_.begin(), orders_.end(),
            [](const RangeGridLifecycleOrder& o) { return o.positionOpen; }));
    }

    const std::vector<RangeGridLifecycleOrder>& orders() const { return orders_; }
    bool active() const { return active_; }

private:
    static bool sameLevel(const RangeGridLevelCandidate& a,
                          const RangeGridLevelCandidate& b) {
        const auto near = [](double x, double y) {
            return std::abs(x - y) <= 1e-9 * std::max({1.0, std::abs(x), std::abs(y)});
        };
        return a.isLong == b.isLong && near(a.entry, b.entry) &&
               near(a.stop, b.stop) && near(a.target, b.target) &&
               near(a.quantity, b.quantity);
    }

    std::vector<RangeGridLifecycleOrder>::iterator find(std::uint64_t id) {
        return std::find_if(orders_.begin(), orders_.end(),
            [&](const RangeGridLifecycleOrder& o) { return o.id == id; });
    }

    void cancelPending(UpdateResult& out, std::size_t barIndex,
                       std::int64_t timestampMs, const char*) {
        for (auto& order : orders_) {
            if (!order.pending) continue;
            order.pending = false;
            out.events.push_back({RangeGridLifecycleEventType::OrderCancelled,
                order.id, barIndex, timestampMs, order.level});
        }
    }

    std::vector<RangeGridLifecycleOrder> orders_;
    std::uint64_t nextId_ = 1;
    bool active_ = false;
};

} // namespace research
