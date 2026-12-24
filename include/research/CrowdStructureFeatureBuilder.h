#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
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
        // Bound both publication delay and the age of the underlying period.
        return decisionTimeMs - availableAtTimeMs <= maxAgeMs &&
               decisionTimeMs - periodEndTimeMs <= maxAgeMs;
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
    std::int64_t commonPeriodEndTimeMs = 0;
    std::int64_t latestAvailableAtTimeMs = 0;
    double globalAccountLogRatio = 0.0;
    double topTraderAccountLogRatio = 0.0;
    double topTraderPositionLogRatio = 0.0;
    double accountCohortDisagreement = 0.0;
    double positionAccountDisagreement = 0.0;
    bool valid = false;
};

class CrowdStructureFeatureBuilder {
public:
    // Only a common completed period across all three metrics is accepted.
    // This prevents asynchronous observations from creating false cohort gaps.
    // maxAgeMs is explicit; no implicit forward-fill is performed.
    static CrowdStructureFrame build(
        const std::vector<CrowdStructureObservation>& observations,
        const std::string& symbol,
        std::int64_t decisionTimeMs,
        std::int64_t maxAgeMs) {
        CrowdStructureFrame frame;
        frame.decisionTimeMs = decisionTimeMs;
        using RowMap = std::map<std::int64_t, const CrowdStructureObservation*>;
        RowMap global, topAccount, topPosition;

        for (const auto& observation : observations) {
            if (observation.symbol != symbol ||
                !observation.usableAt(decisionTimeMs, maxAgeMs)) {
                continue;
            }
            RowMap* target = nullptr;
            switch (observation.kind) {
            case CrowdMetricKind::GlobalAccountRatio: target = &global; break;
            case CrowdMetricKind::TopTraderAccountRatio: target = &topAccount; break;
            case CrowdMetricKind::TopTraderPositionRatio: target = &topPosition; break;
            }
            if (!target) continue;
            const auto it = target->find(observation.periodEndTimeMs);
            if (it == target->end() ||
                observation.availableAtTimeMs > it->second->availableAtTimeMs) {
                (*target)[observation.periodEndTimeMs] = &observation;
            }
        }

        // Walk newest-to-oldest common period ends; never combine different periods.
        for (auto it = global.rbegin(); it != global.rend(); ++it) {
            const auto a = topAccount.find(it->first);
            const auto p = topPosition.find(it->first);
            if (a == topAccount.end() || p == topPosition.end()) continue;
            const auto* g = it->second;
            const auto* ta = a->second;
            const auto* tp = p->second;
            frame.commonPeriodEndTimeMs = it->first;
            frame.latestAvailableAtTimeMs =
                std::max(g->availableAtTimeMs,
                         std::max(ta->availableAtTimeMs, tp->availableAtTimeMs));
            frame.globalAccountLogRatio = std::log(g->ratio);
            frame.topTraderAccountLogRatio = std::log(ta->ratio);
            frame.topTraderPositionLogRatio = std::log(tp->ratio);
            frame.accountCohortDisagreement =
                frame.topTraderAccountLogRatio - frame.globalAccountLogRatio;
            frame.positionAccountDisagreement =
                frame.topTraderPositionLogRatio - frame.topTraderAccountLogRatio;
            frame.valid = std::isfinite(frame.globalAccountLogRatio) &&
                          std::isfinite(frame.topTraderAccountLogRatio) &&
                          std::isfinite(frame.topTraderPositionLogRatio) &&
                          std::isfinite(frame.accountCohortDisagreement) &&
                          std::isfinite(frame.positionAccountDisagreement);
            if (frame.valid) return frame;
        }
        return frame;
    }
};

} // namespace research
