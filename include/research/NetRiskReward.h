#pragma once

#include <cmath>

namespace research {

struct NetRiskRewardInput {
    double quantity = 0.0;
    double entryPrice = 0.0;
    double stopPrice = 0.0;
    double targetPrice = 0.0;
    double takerFeeRate = 0.0005;
    double slippageBps = 2.0;
    // Signed estimated cash impact over the assumed holding period.
    // Positive is a funding receipt; negative is a funding payment.
    double expectedFundingCashDelta = 0.0;
    bool isLong = true;
};

struct NetRiskRewardResult {
    bool valid = false;
    bool meetsMinimum = false;
    double entryFillPrice = 0.0;
    double stopFillPrice = 0.0;
    double targetFillPrice = 0.0;
    double entryFee = 0.0;
    double stopExitFee = 0.0;
    double targetExitFee = 0.0;
    double grossReward = 0.0;
    double grossRisk = 0.0;
    double netReward = 0.0;
    double netRisk = 0.0;
    double netRR = 0.0;
    const char* reason = "invalid net RR inputs";
};

inline NetRiskRewardResult calculateNetRiskReward(const NetRiskRewardInput& in,
                                                  double minimumNetRR = 0.0) {
    NetRiskRewardResult out;
    const double values[] = {in.quantity, in.entryPrice, in.stopPrice, in.targetPrice,
        in.takerFeeRate, in.slippageBps, in.expectedFundingCashDelta, minimumNetRR};
    for (double value : values) {
        if (!std::isfinite(value)) return out;
    }
    if (in.quantity <= 0.0 || in.entryPrice <= 0.0 || in.stopPrice <= 0.0 ||
        in.targetPrice <= 0.0 || in.takerFeeRate < 0.0 || in.takerFeeRate > 0.1 ||
        in.slippageBps < 0.0 || in.slippageBps >= 10000.0 || minimumNetRR < 0.0 ||
        (in.isLong && !(in.stopPrice < in.entryPrice && in.targetPrice > in.entryPrice)) ||
        (!in.isLong && !(in.targetPrice < in.entryPrice && in.stopPrice > in.entryPrice))) {
        return out;
    }

    const double slip = in.slippageBps / 10000.0;
    out.entryFillPrice = in.entryPrice * (in.isLong ? 1.0 + slip : 1.0 - slip);
    out.stopFillPrice = in.stopPrice * (in.isLong ? 1.0 - slip : 1.0 + slip);
    out.targetFillPrice = in.targetPrice * (in.isLong ? 1.0 - slip : 1.0 + slip);

    out.entryFee = in.quantity * out.entryFillPrice * in.takerFeeRate;
    out.stopExitFee = in.quantity * out.stopFillPrice * in.takerFeeRate;
    out.targetExitFee = in.quantity * out.targetFillPrice * in.takerFeeRate;
    out.grossReward = in.quantity * (in.isLong
        ? out.targetFillPrice - out.entryFillPrice
        : out.entryFillPrice - out.targetFillPrice);
    out.grossRisk = in.quantity * (in.isLong
        ? out.entryFillPrice - out.stopFillPrice
        : out.stopFillPrice - out.entryFillPrice);

    out.netReward = out.grossReward - out.entryFee - out.targetExitFee +
                    in.expectedFundingCashDelta;
    out.netRisk = out.grossRisk + out.entryFee + out.stopExitFee -
                  in.expectedFundingCashDelta;
    if (!std::isfinite(out.netReward) || !std::isfinite(out.netRisk) ||
        out.netReward <= 0.0 || out.netRisk <= 0.0) {
        out.reason = "net reward or net risk is non-positive after costs";
        return out;
    }

    out.netRR = out.netReward / out.netRisk;
    if (!std::isfinite(out.netRR)) {
        out.reason = "net RR is non-finite";
        return out;
    }
    out.valid = true;
    out.meetsMinimum = out.netRR >= minimumNetRR;
    out.reason = out.meetsMinimum ? "net RR meets minimum" : "net RR below minimum";
    return out;
}

} // namespace research
