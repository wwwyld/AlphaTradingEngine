#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace research {

enum class CrowdMetricKind {
    GlobalAccountRatio,
    TopTraderAccountRatio,
    TopTraderPositionRatio
};

struct CrowdStructureObservation {
    std::string symbol;
    CrowdMetricKind kind = CrowdMetricKind::GlobalAccountRatio;
    double ratio = 0.0;
    std::int64_t periodEndTimeMs = 0;
    std::int64_t availableAtTimeMs = 0;
    std::string sourceEndpoint;
    std::string evidenceId;
    std::string evidenceSha256;
    bool mappingValidated = false;
    bool availabilityValidated = false;

    bool usableAt(std::int64_t decisionTimeMs,
                  std::int64_t maxAgeMs) const noexcept {
        if (symbol.empty() || sourceEndpoint.empty() || evidenceId.empty() ||
            !validSha256(evidenceSha256) || !mappingValidated ||
            !availabilityValidated || !std::isfinite(ratio) || ratio <= 0.0 ||
            periodEndTimeMs <= 0 || availableAtTimeMs < periodEndTimeMs ||
            decisionTimeMs < availableAtTimeMs || maxAgeMs < 0) {
            return false;
        }
        return decisionTimeMs - availableAtTimeMs <= maxAgeMs;
    }

private:
    static bool validSha256(const std::string& value) noexcept {
        if (value.size() != 64) return false;
        for (const char c : value) {
            const bool digit = c >= '0' && c <= '9';
            const bool lower = c >= 'a' && c <= 'f';
            const bool upper = c >= 'A' && c <= 'F';
            if (!digit && !lower && !upper) return false;
        }
        return true;
    }
};

struct CrowdStructureFrame {
    std::int64_t decisionTimeMs = 0;
    double globalAccountLogRatio = 0.0;
    double topTraderAccountLogRatio = 0.0;
    double topTraderPositionLogRatio = 0.0;
    double accountCohortDisagreement = 0.0;
    double positionAccountDisagreement = 0.0;
    bool valid = false;
};

class CrowdStructureFeatureBuilder {
public:
    // maxAgeMs is an explicit experiment parameter; no implicit forward-fill.
    static CrowdStructureFrame build(
        const std::vector<CrowdStructureObservation>& observations,
        const std::string& symbol,
        std::int64_t decisionTimeMs,
        std::int64_t maxAgeMs) {
        CrowdStructureFrame frame;
        frame.decisionTimeMs = decisionTimeMs;
        const CrowdStructureObservation* global = nullptr;
        const CrowdStructureObservation* topAccount = nullptr;
        const CrowdStructureObservation* topPosition = nullptr;

        for (const auto& observation : observations) {
            if (observation.symbol != symbol ||
                !observation.usableAt(decisionTimeMs, maxAgeMs)) {
                continue;
            }
            const CrowdStructureObservation** slot = nullptr;
            switch (observation.kind) {
            case CrowdMetricKind::GlobalAccountRatio: slot = &global; break;
            case CrowdMetricKind::TopTraderAccountRatio: slot = &topAccount; break;
            case CrowdMetricKind::TopTraderPositionRatio: slot = &topPosition; break;
            }
            if (slot && (!*slot ||
                observation.availableAtTimeMs > (*slot)->availableAtTimeMs)) {
                *slot = &observation;
            }
        }

        if (!global || !topAccount || !topPosition) return frame;
        frame.globalAccountLogRatio = std::log(global->ratio);
        frame.topTraderAccountLogRatio = std::log(topAccount->ratio);
        frame.topTraderPositionLogRatio = std::log(topPosition->ratio);
        frame.accountCohortDisagreement =
            frame.topTraderAccountLogRatio - frame.globalAccountLogRatio;
        frame.positionAccountDisagreement =
            frame.topTraderPositionLogRatio - frame.topTraderAccountLogRatio;
        frame.valid = std::isfinite(frame.globalAccountLogRatio) &&
                      std::isfinite(frame.topTraderAccountLogRatio) &&
                      std::isfinite(frame.topTraderPositionLogRatio) &&
                      std::isfinite(frame.accountCohortDisagreement) &&
                      std::isfinite(frame.positionAccountDisagreement);
        return frame;
    }
};

} // namespace research
