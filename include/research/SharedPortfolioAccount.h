#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace research {

enum class SharedPortfolioSleeve { Trend, DynamicGrid };
enum class SharedPortfolioSide { Long, Short };
enum class SharedPortfolioEventType {
    SignalAccepted, SignalRejected, OrderPlaced, OrderCancelled,
    PositionOpened, PositionMarked, FundingCharged, PositionClosed,
    RegimeHandoff, EndOfDataSettlement
};

struct SharedPortfolioOpenPosition {
    std::uint64_t positionId = 0;
    SharedPortfolioSleeve sleeve = SharedPortfolioSleeve::Trend;
    SharedPortfolioSide side = SharedPortfolioSide::Long;
    double quantity = 0.0;
    double markPrice = 0.0;
    double stopRisk = 0.0;
    double grossNotional = 0.0;
    double unrealizedPnl = 0.0;
};

struct SharedPortfolioAccountState {
    // Realized cash equity after booked fees and funding, before open PnL.
    double realizedEquity = 0.0;
    std::vector<SharedPortfolioOpenPosition> positions;
};

struct SharedPortfolioAccountSnapshot {
    bool valid = false;
    double realizedEquity = 0.0;
    double unrealizedPnl = 0.0;
    double markedEquity = 0.0;
    double openStopRisk = 0.0;
    double openGrossNotional = 0.0;
    std::size_t openPositions = 0;
    std::size_t trendPositions = 0;
    std::size_t gridPositions = 0;
};

inline SharedPortfolioAccountSnapshot buildSharedPortfolioAccountSnapshot(
    const SharedPortfolioAccountState& account) {
    SharedPortfolioAccountSnapshot out;
    if (!std::isfinite(account.realizedEquity) || account.realizedEquity <= 0.0)
        return out;
    out.realizedEquity = account.realizedEquity;
    for (const auto& p : account.positions) {
        const double values[] = {p.quantity, p.markPrice, p.stopRisk,
                                 p.grossNotional, p.unrealizedPnl};
        for (double value : values)
            if (!std::isfinite(value)) return SharedPortfolioAccountSnapshot{};
        if (p.positionId == 0 || p.quantity <= 0.0 || p.markPrice <= 0.0 ||
            p.stopRisk < 0.0 || p.grossNotional < 0.0)
            return SharedPortfolioAccountSnapshot{};
        out.unrealizedPnl += p.unrealizedPnl;
        out.openStopRisk += p.stopRisk;
        out.openGrossNotional += p.grossNotional;
        ++out.openPositions;
        if (p.sleeve == SharedPortfolioSleeve::Trend) ++out.trendPositions;
        else if (p.sleeve == SharedPortfolioSleeve::DynamicGrid) ++out.gridPositions;
        else return SharedPortfolioAccountSnapshot{};
    }
    out.markedEquity = out.realizedEquity + out.unrealizedPnl;
    out.valid = std::isfinite(out.markedEquity) && out.markedEquity > 0.0 &&
                std::isfinite(out.openStopRisk) &&
                std::isfinite(out.openGrossNotional);
    if (!out.valid) return SharedPortfolioAccountSnapshot{};
    return out;
}

struct SharedPortfolioLedgerEvent {
    std::uint64_t sequence = 0;
    std::int64_t timestampMs = 0;
    SharedPortfolioEventType type = SharedPortfolioEventType::SignalAccepted;
    SharedPortfolioSleeve sleeve = SharedPortfolioSleeve::Trend;
    std::uint64_t orderId = 0;
    std::uint64_t positionId = 0;
    double price = 0.0;
    double quantity = 0.0;
    double fee = 0.0;
    double funding = 0.0;
    double realizedPnl = 0.0;
    double markedEquity = 0.0;
    std::string reason;
};

// Enforces a stable append-only event order. Callers process equal-timestamp
// events in their explicit priority order; timestamps may never move backward.
class SharedPortfolioLedger {
public:
    bool append(SharedPortfolioLedgerEvent event) {
        if (event.timestampMs < 0 ||
            (!events_.empty() && event.timestampMs < events_.back().timestampMs))
            return false;
        const double values[] = {event.price, event.quantity, event.fee,
                                 event.funding, event.realizedPnl, event.markedEquity};
        for (double value : values)
            if (!std::isfinite(value)) return false;
        event.sequence = nextSequence_++;
        events_.push_back(std::move(event));
        return true;
    }

    const std::vector<SharedPortfolioLedgerEvent>& events() const { return events_; }

private:
    std::uint64_t nextSequence_ = 1;
    std::vector<SharedPortfolioLedgerEvent> events_;
};

} // namespace research
