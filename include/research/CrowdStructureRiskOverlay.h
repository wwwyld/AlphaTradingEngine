#pragma once

#include "research/CrowdStructureFeatureBuilder.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace research {

struct CrowdStructureRiskDecision {
    bool allow = true;
    double riskMultiplier = 1.0;
    bool usedCrowdFeatures = false;
    bool fallbackToRecursiveState = true;
};

struct CrowdStructureRiskAdvice {
    bool valid = false;
    bool veto = false;
    double riskMultiplier = 1.0;
};

class CrowdStructureRiskOverlay {
public:
    // G29 is strictly subordinate to G28: it may preserve, reduce, or veto
    // an existing trend decision, but can never reverse a side or add risk.
    static CrowdStructureRiskDecision apply(
        bool recursiveStateAllows,
        double recursiveRiskMultiplier,
        const CrowdStructureFrame& frame,
        const CrowdStructureRiskAdvice& advice) noexcept {
        CrowdStructureRiskDecision out;
        out.allow = recursiveStateAllows;
        out.riskMultiplier = std::isfinite(recursiveRiskMultiplier)
            ? std::clamp(recursiveRiskMultiplier, 0.0, 1.0) : 0.0;

        if (!recursiveStateAllows || out.riskMultiplier <= 0.0) {
            out.allow = false;
            out.riskMultiplier = 0.0;
            return out;
        }

        // Missing, stale, unverified or unmodelled crowd data must be a
        // bit-for-bit decision fallback to G28 (no new veto/reduction).
        if (!frame.valid || !advice.valid ||
            !std::isfinite(advice.riskMultiplier) ||
            advice.riskMultiplier <= 0.0 || advice.riskMultiplier > 1.0) {
            out.usedCrowdFeatures = false;
            out.fallbackToRecursiveState = true;
            return out;
        }

        out.usedCrowdFeatures = true;
        out.fallbackToRecursiveState = false;
        if (advice.veto) {
            out.allow = false;
            out.riskMultiplier = 0.0;
            return out;
        }
        out.riskMultiplier *= advice.riskMultiplier;
        return out;
    }
};

} // namespace research
