#pragma once

#include "market/Candle.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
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

// fundingCostRate is the estimated total funding drag over the planned hold,
// expressed as a fraction of entry notional (not a per-8h rate).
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


// Initial conservative plan: lower-half bids target the opposite range edge;
// upper-half offers target the opposite edge. Stops sit beyond the invalidated
// edge. This is a range-swing grid candidate, not a same-cell scalp grid.
struct RangeGridPlanConfig {
    std::size_t intervals = 8;
    double stopBufferAtr = 0.25;
    double minimumHeightAtr = 2.0;
    double costSafetyMarginRate = 0.0005;
    double quantityPerLevel = 0.001;
    double minimumNetRewardRisk = 2.5;
    std::size_t minimumEligibleLevels = 2;
};

struct RangeGridPlan {
    bool eligible = false;
    std::vector<RangeGridLevelCandidate> levels;
    std::size_t rejectedLevels = 0;
    std::size_t proposedLevels = 0;
};

inline RangeGridPlan buildRangeGridPlan(
    const DynamicRangeBounds& bounds,
    const RangeGridPlanConfig& config,
    const RangeGridCostModel& costs) {
    RangeGridPlan plan;
    if (!bounds.valid || bounds.height <= 0.0 || bounds.atr <= 0.0 ||
        !std::isfinite(bounds.heightAtr) ||
        !std::isfinite(config.minimumHeightAtr) || config.minimumHeightAtr < 0.0 ||
        bounds.heightAtr < config.minimumHeightAtr ||
        config.intervals < 2 || !std::isfinite(config.stopBufferAtr) ||
        config.stopBufferAtr <= 0.0 ||
        !std::isfinite(config.quantityPerLevel) || config.quantityPerLevel <= 0.0 ||
        !std::isfinite(config.minimumNetRewardRisk) ||
        config.minimumNetRewardRisk <= 0.0 || config.minimumEligibleLevels == 0)
        return plan;

    const double spacing = bounds.height / static_cast<double>(config.intervals);
    const double midpoint = (bounds.support + bounds.resistance) * 0.5;
    const double stopBuffer = bounds.atr * config.stopBufferAtr;
    if (!std::isfinite(spacing) || spacing <= 0.0 ||
        !std::isfinite(midpoint) || midpoint <= 0.0 ||
        !std::isfinite(stopBuffer) || stopBuffer <= 0.0 ||
        !std::isfinite(config.costSafetyMarginRate) ||
        config.costSafetyMarginRate < 0.0) return plan;

    // Require one grid interval to clear the complete modeled round-trip
    // execution-cost hurdle before any individual level is considered.
    const double roundTripCostRate = costs.entryFeeRate + costs.exitFeeRate +
        costs.entrySlippageRate + costs.exitSlippageRate +
        costs.fundingCostRate + config.costSafetyMarginRate;
    if (!std::isfinite(roundTripCostRate) || roundTripCostRate < 0.0 ||
        spacing / midpoint < roundTripCostRate) return plan;

    for (std::size_t i = 1; i < config.intervals; ++i) {
        const double entry = bounds.support + spacing * static_cast<double>(i);
        RangeGridLevelCandidate candidate;
        candidate.entry = entry;
        candidate.quantity = config.quantityPerLevel;
        if (entry < midpoint) {
            candidate.isLong = true;
            candidate.target = bounds.resistance;
            candidate.stop = bounds.support - stopBuffer;
        } else if (entry > midpoint) {
            candidate.isLong = false;
            candidate.target = bounds.support;
            candidate.stop = bounds.resistance + stopBuffer;
        } else {
            ++plan.proposedLevels;
            ++plan.rejectedLevels;
            continue;
        }
        ++plan.proposedLevels;
        const auto assessment = assessRangeGridLevel(
            candidate, costs, config.minimumNetRewardRisk);
        if (assessment.eligible) plan.levels.push_back(candidate);
        else ++plan.rejectedLevels;
    }
    plan.eligible = plan.levels.size() >= config.minimumEligibleLevels;
    if (!plan.eligible) plan.levels.clear();
    return plan;
}


// Causal swing-structure estimator used by G39. A pivot is only admitted after
// two bars have closed to its right; nearby confirmed pivots are clustered by
// an ATR-scaled tolerance. The nearest valid support below and resistance
// above the current close must each have at least two independent pivot hits.
struct SwingStructureBoundsConfig {
    std::size_t lookbackBars = 48;
    std::size_t atrPeriod = 14;
    std::size_t confirmationBars = 2;
    std::size_t minimumTouches = 2;
    double clusterToleranceAtr = 0.45;
    double minimumHeightAtr = 2.0;
};

class SwingStructureBoundsEstimator {
public:
    explicit SwingStructureBoundsEstimator(SwingStructureBoundsConfig config = {})
        : config_(config) {}

    DynamicRangeBounds estimate(const market::KlineSeries& series,
                                std::size_t lastClosedBar) const {
        DynamicRangeBounds out;
        if (config_.lookbackBars < 8 || config_.atrPeriod == 0 ||
            config_.confirmationBars == 0 || config_.minimumTouches < 2 ||
            !std::isfinite(config_.clusterToleranceAtr) ||
            config_.clusterToleranceAtr <= 0.0 ||
            lastClosedBar >= series.candles.size() ||
            lastClosedBar + 1 < config_.lookbackBars ||
            lastClosedBar + 1 < config_.atrPeriod + 1) return out;

        const std::size_t first = lastClosedBar + 1 - config_.lookbackBars;
        const std::size_t atrFirst = lastClosedBar + 1 - config_.atrPeriod;
        double trSum = 0.0;
        for (std::size_t i = atrFirst; i <= lastClosedBar; ++i) {
            const auto& c = series.candles[i];
            const auto& p = series.candles[i - 1];
            if (!validCandle(c) || !std::isfinite(p.close) || p.close <= 0.0)
                return out;
            trSum += std::max({c.high - c.low, std::abs(c.high - p.close),
                               std::abs(c.low - p.close)});
        }
        const double atr = trSum / static_cast<double>(config_.atrPeriod);
        if (!std::isfinite(atr) || atr <= 0.0) return out;

        struct Cluster { double sum = 0.0; std::size_t hits = 0; std::size_t last = 0; };
        std::vector<Cluster> lows, highs;
        const std::size_t confirm = config_.confirmationBars;
        if (lastClosedBar < first + 2 * confirm) return out;
        const double tolerance = atr * config_.clusterToleranceAtr;
        for (std::size_t k = first + confirm; k + confirm <= lastClosedBar; ++k) {
            bool pivotLow = true, pivotHigh = true;
            for (std::size_t d = 1; d <= confirm; ++d) {
                const auto& left = series.candles[k - d];
                const auto& right = series.candles[k + d];
                if (!validCandle(left) || !validCandle(right)) return out;
                if (series.candles[k].low > left.low ||
                    series.candles[k].low > right.low) pivotLow = false;
                if (series.candles[k].high < left.high ||
                    series.candles[k].high < right.high) pivotHigh = false;
            }
            auto add = [&](std::vector<Cluster>& clusters, double value) {
                auto it = std::find_if(clusters.begin(), clusters.end(),
                    [&](const Cluster& c) {
                        return std::abs(c.sum / static_cast<double>(c.hits) - value)
                            <= tolerance;
                    });
                if (it == clusters.end()) clusters.push_back({value, 1, k});
                else { it->sum += value; ++it->hits; it->last = k; }
            };
            if (pivotLow) add(lows, series.candles[k].low);
            if (pivotHigh) add(highs, series.candles[k].high);
        }

        const double price = series.candles[lastClosedBar].close;
        auto select = [&](const std::vector<Cluster>& clusters, bool support,
                          double& level, std::size_t& hits) {
            bool found = false;
            double bestScore = -std::numeric_limits<double>::infinity();
            for (const auto& c : clusters) {
                const double value = c.sum / static_cast<double>(c.hits);
                if (c.hits < config_.minimumTouches ||
                    (support ? value >= price : value <= price)) continue;
                const double distanceAtr = std::abs(price - value) / atr;
                // Reward repeated independent reactions, prefer nearby zones,
                // and mildly prefer more recently confirmed structure.
                const double recency = static_cast<double>(c.last - first) /
                    static_cast<double>(std::max<std::size_t>(1, lastClosedBar - first));
                const double score = static_cast<double>(c.hits) * 2.0 -
                    distanceAtr + recency * 0.25;
                if (!found || score > bestScore) {
                    found = true; bestScore = score; level = value; hits = c.hits;
                }
            }
            return found;
        };
        std::size_t supportHits = 0, resistanceHits = 0;
        double support = 0.0, resistance = 0.0;
        if (!select(lows, true, support, supportHits) ||
            !select(highs, false, resistance, resistanceHits) ||
            resistance <= support) return out;

        out.support = support;
        out.resistance = resistance;
        out.height = resistance - support;
        out.atr = atr;
        out.heightAtr = out.height / atr;
        out.firstBar = first;
        out.lastBar = lastClosedBar;
        out.valid = std::isfinite(out.heightAtr);
        return out;
    }

    bool heightEligible(const DynamicRangeBounds& bounds) const {
        return bounds.valid && bounds.height > 0.0 && bounds.atr > 0.0 &&
            std::isfinite(bounds.heightAtr) &&
            bounds.heightAtr >= config_.minimumHeightAtr;
    }

private:
    static bool validCandle(const market::Candle& c) {
        return std::isfinite(c.high) && std::isfinite(c.low) &&
            std::isfinite(c.close) && c.high >= c.low &&
            c.low > 0.0 && c.close > 0.0;
    }
    SwingStructureBoundsConfig config_;
};

} // namespace research
