#include "research/CrowdStructureRiskOverlay.h"

#include <cmath>
#include <iostream>

int main() {
    using namespace research;
    constexpr double baseRisk = 0.5;

    CrowdStructureFrame unavailable;
    CrowdStructureRiskAdvice noModel;
    const auto missing = CrowdStructureRiskOverlay::apply(
        true, baseRisk, unavailable, noModel);
    if (!missing.allow || missing.riskMultiplier != baseRisk ||
        missing.usedCrowdFeatures || !missing.fallbackToRecursiveState) return 1;

    CrowdStructureFrame validFrame;
    validFrame.valid = true;
    CrowdStructureRiskAdvice malformed;
    malformed.valid = true;
    malformed.riskMultiplier = 1.5; // G29 must never increase risk.
    const auto rejectedAdvice = CrowdStructureRiskOverlay::apply(
        true, baseRisk, validFrame, malformed);
    if (!rejectedAdvice.allow || rejectedAdvice.riskMultiplier != baseRisk ||
        rejectedAdvice.usedCrowdFeatures ||
        !rejectedAdvice.fallbackToRecursiveState) return 2;

    CrowdStructureRiskAdvice reduce;
    reduce.valid = true;
    reduce.riskMultiplier = 0.5;
    const auto reduced = CrowdStructureRiskOverlay::apply(
        true, baseRisk, validFrame, reduce);
    if (!reduced.allow || std::abs(reduced.riskMultiplier - 0.25) > 1e-12 ||
        !reduced.usedCrowdFeatures || reduced.fallbackToRecursiveState) return 3;

    reduce.veto = true;
    const auto vetoed = CrowdStructureRiskOverlay::apply(
        true, baseRisk, validFrame, reduce);
    if (vetoed.allow || vetoed.riskMultiplier != 0.0 ||
        !vetoed.usedCrowdFeatures) return 4;

    // G29 cannot revive a G28 veto or increase its risk budget.
    const auto baseVeto = CrowdStructureRiskOverlay::apply(
        false, 0.0, validFrame, reduce);
    if (baseVeto.allow || baseVeto.riskMultiplier != 0.0) return 5;

    const auto invalidBaseRisk = CrowdStructureRiskOverlay::apply(
        true, 2.0, unavailable, noModel);
    if (!invalidBaseRisk.allow || invalidBaseRisk.riskMultiplier != 2.0 ||
        !invalidBaseRisk.fallbackToRecursiveState) return 6;

    std::cout << "crowd structure risk overlay fallback tests passed\n";
    return 0;
}
