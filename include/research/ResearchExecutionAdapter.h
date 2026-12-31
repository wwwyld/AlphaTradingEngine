#pragma once

#include "research/ResearchAccountLedger.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <utility>

namespace research {

struct ResearchExecutionAdapterConfig {
    std::string symbol = "BTCUSDT";
    double takerFeeRate = 0.0005;
    double slippageBps = 2.0;
};

enum class ResearchExecutionStatus {
    Filled,
    RiskRejected,
    DuplicateRequest,
    InvalidRequest,
    LedgerRejected
};

struct ResearchExecutionRequest {
    std::string requestId;
    std::string symbol = "BTCUSDT";
    // Positive quantity buys/increases long exposure; negative sells/increases short exposure.
    double signedQuantity = 0.0;
    double expectedPrice = 0.0;
    double stopPrice = 0.0;
    std::int64_t timestampMs = 0;
    bool reduceOnly = false;
};

struct ResearchExecutionResult {
    ResearchExecutionStatus status = ResearchExecutionStatus::InvalidRequest;
    RiskCheckResult riskResult = RiskCheckResult::InvalidInput;
    LedgerResult ledgerResult = LedgerResult::InvalidInput;
    bool hasFill = false;
    ResearchFill fill;
    ResearchAccountSnapshot snapshot;
};

enum class ResearchEventResult {
    Applied,
    Duplicate,
    InvalidInput
};

// Research-only execution simulator. It has no exchange client and cannot
// submit orders. The ledger remains the sole source of account state.
class ResearchExecutionAdapter {
public:
    explicit ResearchExecutionAdapter(
        ResearchAccountLedger& ledger,
        ResearchExecutionAdapterConfig config = {})
        : ledger_(ledger), config_(std::move(config))
    {
        valid_ = ledger_.valid() && !config_.symbol.empty() &&
            std::isfinite(config_.takerFeeRate) &&
            config_.takerFeeRate >= 0.0 && config_.takerFeeRate <= 0.1 &&
            std::isfinite(config_.slippageBps) &&
            config_.slippageBps >= 0.0 && config_.slippageBps < 10000.0 &&
            config_.symbol == ledger_.config().symbol &&
            std::abs(config_.takerFeeRate - ledger_.config().closeTakerFeeRate) <= 1e-12 &&
            std::abs(config_.slippageBps - ledger_.config().closeSlippageBps) <= 1e-12;
    }

    bool valid() const { return valid_; }

    ResearchExecutionResult execute(const ResearchExecutionRequest& request)
    {
        ResearchExecutionResult out;
        out.snapshot = ledger_.snapshot();
        if (!valid_ || request.requestId.empty() || request.symbol != config_.symbol ||
            !std::isfinite(request.signedQuantity) ||
            !std::isfinite(request.expectedPrice) || !std::isfinite(request.stopPrice) ||
            request.signedQuantity == 0.0 || request.expectedPrice <= 0.0 ||
            request.stopPrice <= 0.0 || request.timestampMs <= 0 ||
            request.timestampMs < lastEventTimestamp_ ||
            !hasMarkTimestamp_ || lastMarkTimestamp_ != request.timestampMs) {
            out.status = ResearchExecutionStatus::InvalidRequest;
            return out;
        }
        if (seenRequestIds_.count(request.requestId) != 0) {
            out.status = ResearchExecutionStatus::DuplicateRequest;
            return out;
        }
        seenRequestIds_.insert(request.requestId);

        const bool isBuy = request.signedQuantity > 0.0;
        const double slip = config_.slippageBps / 10000.0;
        const double fillPrice = request.expectedPrice *
            (isBuy ? 1.0 + slip : 1.0 - slip);
        const double quantity = std::abs(request.signedQuantity);
        if (!std::isfinite(fillPrice) || fillPrice <= 0.0) {
            out.status = ResearchExecutionStatus::InvalidRequest;
            return out;
        }

        // The ledger risk check models adverse entry slippage internally.
        // Pass the unslipped reference price so stop-risk costs are not counted twice.
        out.riskResult = ledger_.checkOrderRisk(
            request.signedQuantity, request.expectedPrice,
            request.stopPrice, request.reduceOnly);
        if (out.riskResult != RiskCheckResult::Approved) {
            out.status = ResearchExecutionStatus::RiskRejected;
            out.snapshot = ledger_.snapshot();
            return out;
        }
        const double fee = quantity * fillPrice * config_.takerFeeRate;
        if (!std::isfinite(fillPrice) || fillPrice <= 0.0 ||
            !std::isfinite(fee) || fee < 0.0) {
            out.status = ResearchExecutionStatus::InvalidRequest;
            return out;
        }

        ResearchFill fill;
        fill.fillId = "research-fill:" + request.requestId;
        fill.orderId = "research-order:" + request.requestId;
        fill.symbol = request.symbol;
        fill.timestamp = request.timestampMs;
        fill.quantity = quantity;
        fill.price = fillPrice;
        fill.feeAmount = fee;
        fill.isBuy = isBuy;
        fill.isMaker = false;

        out.ledgerResult = ledger_.applyFill(fill);
        if (out.ledgerResult != LedgerResult::Applied) {
            out.status = ResearchExecutionStatus::LedgerRejected;
            out.snapshot = ledger_.snapshot();
            return out;
        }

        lastEventTimestamp_ = request.timestampMs;
        out.status = ResearchExecutionStatus::Filled;
        out.hasFill = true;
        out.fill = fill;
        out.snapshot = ledger_.snapshot();
        return out;
    }

    ResearchEventResult markToMarket(double markPrice, std::int64_t timestampMs)
    {
        if (!valid_ || !std::isfinite(markPrice) || markPrice <= 0.0 ||
            timestampMs <= 0 || timestampMs < lastEventTimestamp_)
            return ResearchEventResult::InvalidInput;
        if (!ledger_.markToMarket(markPrice))
            return ResearchEventResult::InvalidInput;
        lastEventTimestamp_ = timestampMs;
        lastMarkTimestamp_ = timestampMs;
        hasMarkTimestamp_ = true;
        return ResearchEventResult::Applied;
    }

    ResearchEventResult applyFunding(const LedgerFundingEvent& event)
    {
        if (!valid_ || event.eventId.empty() || event.timestamp <= 0 ||
            event.timestamp < lastEventTimestamp_)
            return ResearchEventResult::InvalidInput;
        // Funding must use a mark explicitly recorded at the funding timestamp;
        // silently settling against a stale mark would make the result ambiguous.
        if (ledger_.snapshot().signedPositionQty != 0.0 &&
            (!hasMarkTimestamp_ || lastMarkTimestamp_ != event.timestamp))
            return ResearchEventResult::InvalidInput;

        const LedgerResult result = ledger_.applyFunding(event);
        if (result == LedgerResult::Applied) {
            lastEventTimestamp_ = event.timestamp;
            return ResearchEventResult::Applied;
        }
        return result == LedgerResult::Duplicate
            ? ResearchEventResult::Duplicate : ResearchEventResult::InvalidInput;
    }

    const ResearchAccountSnapshot& snapshot() const { return ledger_.snapshot(); }

private:
    ResearchAccountLedger& ledger_;
    ResearchExecutionAdapterConfig config_;
    std::unordered_set<std::string> seenRequestIds_;
    std::int64_t lastEventTimestamp_ = 0;
    std::int64_t lastMarkTimestamp_ = 0;
    bool hasMarkTimestamp_ = false;
    bool valid_ = false;
};

} // namespace research
