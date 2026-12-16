#pragma once

#include "market/Candle.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace research {

struct DynamicRangeBoundsConfig {
    std::size_t lookbackBars = 48;
    std::size_t atrPeriod = 14;
    double minimumHeightAtr = 2.0;
};

struct DynamicRangeBounds {
    bool valid = false;
    double support = 0.0;
    double resistance = 0.0;
    double height = 0.0;
    double atr = 0.0;
    double heightAtr = 0.0;
    std::size_t firstBar = 0;
    std::size_t lastBar = 0;
};

struct RangeGridCostModel {
    double entryFeeRate = 0.0;
    double exitFeeRate = 0.0;
    double entrySlippageRate = 0.0;
    double exitSlippageRate = 0.0;
    double fundingCostRate = 0.0;
};

struct RangeGridLevelCandidate {
    bool isLong = true;
    double entry = 0.0;
    double target = 0.0;
    double stop = 0.0;
    double quantity = 0.0;
};

struct RangeGridLevelAssessment {
    bool valid = false;
    bool eligible = false;
    double netReward = 0.0;
    double netRisk = 0.0;
    double netRewardRisk = 0.0;
};

class DynamicRangeBoundsEstimator {
public:
    explicit DynamicRangeBoundsEstimator(DynamicRangeBoundsConfig config = {})
        : config_(config) {}

    // lastClosedBar is inclusive. Callers must pass the index of the latest
    // fully closed candle available at the decision timestamp.
    DynamicRangeBounds estimate(const market::KlineSeries& series,
                                std::size_t lastClosedBar) const {
        DynamicRangeBounds out;
        if (config_.lookbackBars < 2 || config_.atrPeriod == 0 ||
            !std::isfinite(config_.minimumHeightAtr) ||
            config_.minimumHeightAtr < 0.0 ||
            lastClosedBar >= series.candles.size() ||
            lastClosedBar + 1 < config_.lookbackBars ||
            lastClosedBar + 1 < config_.atrPeriod + 1) return out;

        const std::size_t first = lastClosedBar + 1 - config_.lookbackBars;
        double support = series.candles[first].low;
        double resistance = series.candles[first].high;
        for (std::size_t i = first; i <= lastClosedBar; ++i) {
            const auto& c = series.candles[i];
            if (!validCandle(c)) return out;
            support = std::min(support, c.low);
            resistance = std::max(resistance, c.high);
        }

        const std::size_t atrFirst = lastClosedBar + 1 - config_.atrPeriod;
        double trSum = 0.0;
        for (std::size_t i = atrFirst; i <= lastClosedBar; ++i) {
            const auto& c = series.candles[i];
            const auto& previous = series.candles[i - 1];
            if (!validCandle(c) || !std::isfinite(previous.close) ||
                previous.close <= 0.0) return out;
            const double tr = std::max({c.high - c.low,
                std::abs(c.high - previous.close),
                std::abs(c.low - previous.close)});
            trSum += tr;
        }

        const double atr = trSum / static_cast<double>(config_.atrPeriod);
        const double height = resistance - support;
        if (!std::isfinite(atr) || !std::isfinite(height) ||
            atr <= 0.0 || height <= 0.0) return out;

        out.support = support;
        out.resistance = resistance;
        out.height = height;
        out.atr = atr;
        out.heightAtr = height / atr;
        out.firstBar = first;
        out.lastBar = lastClosedBar;
        out.valid = std::isfinite(out.heightAtr);
        return out;
    }

    bool heightEligible(const DynamicRangeBounds& bounds) const {
        return bounds.valid && bounds.height > 0.0 && bounds.atr > 0.0 &&
               bounds.heightAtr >= config_.minimumHeightAtr;
    }

private:
    static bool validCandle(const market::Candle& c) {
        return std::isfinite(c.high) && std::isfinite(c.low) &&
               std::isfinite(c.close) && c.high >= c.low &&
               c.low > 0.0 && c.close > 0.0;
    }

    DynamicRangeBoundsConfig config_;
};

// RR is evaluated in quote currency after modeled costs. Each enabled grid
// level must pass independently; a wide range does not excuse a poor level.
inline RangeGridLevelAssessment assessRangeGridLevel(
    const RangeGridLevelCandidate& level,
    const RangeGridCostModel& costs,
    double minimumNetRewardRisk = 2.5) {
    RangeGridLevelAssessment out;
    const double values[] = {level.entry, level.target, level.stop,
        level.quantity, costs.entryFeeRate, costs.exitFeeRate,
        costs.entrySlippageRate, costs.exitSlippageRate,
        costs.fundingCostRate, minimumNetRewardRisk};
    for (double value : values)
        if (!std::isfinite(value)) return out;
    if (level.entry <= 0.0 || level.target <= 0.0 || level.stop <= 0.0 ||
        level.quantity <= 0.0 || minimumNetRewardRisk <= 0.0 ||
        costs.entryFeeRate < 0.0 || costs.exitFeeRate < 0.0 ||
        costs.entrySlippageRate < 0.0 || costs.exitSlippageRate < 0.0 ||
        costs.fundingCostRate < 0.0) return out;

    const bool geometryValid = level.isLong
        ? (level.target > level.entry && level.stop < level.entry)
        : (level.target < level.entry && level.stop > level.entry);
    if (!geometryValid) return out;

    const double rewardDistance = std::abs(level.target - level.entry);
    const double riskDistance = std::abs(level.entry - level.stop);
    const double rewardCostRate = costs.entryFeeRate + costs.exitFeeRate +
        costs.entrySlippageRate + costs.exitSlippageRate +
        costs.fundingCostRate;
    const double riskCostRate = costs.entryFeeRate + costs.exitFeeRate +
        costs.entrySlippageRate + costs.exitSlippageRate +
        costs.fundingCostRate;
    const double unitReward = rewardDistance - level.entry * rewardCostRate;
    const double unitRisk = riskDistance + level.entry * riskCostRate;
    out.netReward = unitReward * level.quantity;
    out.netRisk = unitRisk * level.quantity;
    if (!std::isfinite(out.netReward) || !std::isfinite(out.netRisk) ||
        out.netReward <= 0.0 || out.netRisk <= 0.0) return out;

    out.netRewardRisk = out.netReward / out.netRisk;
    out.valid = std::isfinite(out.netRewardRisk);
    out.eligible = out.valid && out.netRewardRisk >= minimumNetRewardRisk;
    return out;
}

} // namespace research
