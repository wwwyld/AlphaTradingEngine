#pragma once

#include <cmath>
#include <cstdint>

namespace account {

// Binance USD-M funding is settled at discrete funding timestamps.
// Positive rates mean longs pay shorts; negative rates reverse the direction.
struct FundingSettlementResult {
    bool applied = false;
    double cashDelta = 0.0;
    double fundingRate = 0.0;
    std::int64_t fundingTimeMs = 0;
    const char* reason = "invalid funding event";
};

class FundingSettlementGuard {
public:
    FundingSettlementResult settle(double signedPositionQty,
                                   double markPrice,
                                   double fundingRate,
                                   std::int64_t fundingTimeMs) {
        FundingSettlementResult result;
        result.fundingRate = fundingRate;
        result.fundingTimeMs = fundingTimeMs;

        if (!std::isfinite(signedPositionQty) || !std::isfinite(markPrice) ||
            !std::isfinite(fundingRate) || markPrice <= 0.0 ||
            fundingTimeMs <= 0 || std::abs(signedPositionQty) <= 1e-12) {
            result.reason = "invalid funding inputs or flat position";
            return result;
        }
        if (fundingTimeMs <= lastProcessedFundingTimeMs_) {
            result.reason = "funding event already processed or out of order";
            return result;
        }

        // Positive funding: long (positive quantity) pays; short receives.
        // Notional is quantity magnitude times the settlement mark price.
        const double payment = -signedPositionQty * markPrice * fundingRate;
        if (!std::isfinite(payment)) {
            result.reason = "funding payment overflow";
            return result;
        }

        const double nextTotalFundingPaid = totalFundingPaid_ + payment;
        if (!std::isfinite(nextTotalFundingPaid)) {
            result.reason = "cumulative funding impact overflow";
            return result;
        }
        lastProcessedFundingTimeMs_ = fundingTimeMs;
        totalFundingPaid_ = nextTotalFundingPaid;
        result.applied = true;
        result.cashDelta = payment;
        result.reason = "funding settlement applied";
        return result;
    }

    std::int64_t lastProcessedFundingTimeMs() const {
        return lastProcessedFundingTimeMs_;
    }

    double totalFundingPaid() const {
        return totalFundingPaid_;
    }

    bool restore(std::int64_t lastProcessedFundingTimeMs, double totalFundingPaid) {
        if (lastProcessedFundingTimeMs < 0 || !std::isfinite(totalFundingPaid)) return false;
        lastProcessedFundingTimeMs_ = lastProcessedFundingTimeMs;
        totalFundingPaid_ = totalFundingPaid;
        return true;
    }

private:
    std::int64_t lastProcessedFundingTimeMs_ = 0;
    // Signed cash impact: payments are negative, receipts are positive.
    double totalFundingPaid_ = 0.0;
};

} // namespace account
