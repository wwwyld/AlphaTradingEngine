#include "research/CrowdStructureFeatureBuilder.h"

#include <cmath>
#include <iostream>
#include <vector>

int main() {
    using namespace research;
    constexpr std::int64_t periodEnd = 1'000'000;
    constexpr std::int64_t availableAt = 1'060'000;
    constexpr std::int64_t decision = 1'120'000;
    const std::string sha(64, 'a');

    std::vector<CrowdStructureObservation> rows;
    const auto add = [&](CrowdMetricKind kind, double ratio, const char* id) {
        CrowdStructureObservation row;
        row.symbol = "BTCUSDT";
        row.kind = kind;
        row.ratio = ratio;
        row.periodEndTimeMs = periodEnd;
        row.availableAtTimeMs = availableAt;
        row.sourceEndpoint = "official-test-endpoint";
        row.evidenceId = id;
        row.evidenceSha256 = sha;
        row.mappingValidated = true;
        row.availabilityValidated = true;
        rows.push_back(row);
    };
    add(CrowdMetricKind::GlobalAccountRatio, 2.0, "global");
    add(CrowdMetricKind::TopTraderAccountRatio, 1.5, "top-account");
    add(CrowdMetricKind::TopTraderPositionRatio, 3.0, "top-position");

    const auto frame = CrowdStructureFeatureBuilder::build(
        rows, "BTCUSDT", decision, 5 * 60 * 1000);
    if (!frame.valid) return 1;
    if (std::abs(frame.globalAccountLogRatio - std::log(2.0)) > 1e-12) return 2;
    if (std::abs(frame.accountCohortDisagreement -
                 (std::log(1.5) - std::log(2.0))) > 1e-12) return 3;
    if (std::abs(frame.positionAccountDisagreement -
                 (std::log(3.0) - std::log(1.5))) > 1e-12) return 4;

    // A future-available observation must never enter a past decision.
    auto futureRows = rows;
    futureRows[0].availableAtTimeMs = decision + 1;
    if (CrowdStructureFeatureBuilder::build(
            futureRows, "BTCUSDT", decision, 5 * 60 * 1000).valid) return 5;

    // Unverified mappings and availability contracts fail closed.
    auto unverifiedRows = rows;
    unverifiedRows[1].mappingValidated = false;
    if (CrowdStructureFeatureBuilder::build(
            unverifiedRows, "BTCUSDT", decision, 5 * 60 * 1000).valid) return 6;

    auto noAvailability = rows;
    noAvailability[2].availabilityValidated = false;
    if (CrowdStructureFeatureBuilder::build(
            noAvailability, "BTCUSDT", decision, 5 * 60 * 1000).valid) return 7;

    auto staleRows = rows;
    if (CrowdStructureFeatureBuilder::build(
            staleRows, "BTCUSDT", decision, 30 * 1000).valid) return 8;

    auto invalidRatio = rows;
    invalidRatio[0].ratio = 0.0;
    if (CrowdStructureFeatureBuilder::build(
            invalidRatio, "BTCUSDT", decision, 5 * 60 * 1000).valid) return 9;

    auto badHash = rows;
    badHash[2].evidenceSha256 = "not-a-sha256";
    if (CrowdStructureFeatureBuilder::build(
            badHash, "BTCUSDT", decision, 5 * 60 * 1000).valid) return 10;

    // Another symbol cannot be mixed into the BTCUSDT feature frame.
    auto wrongSymbol = rows;
    wrongSymbol[2].symbol = "ETHUSDT";
    if (CrowdStructureFeatureBuilder::build(
            wrongSymbol, "BTCUSDT", decision, 5 * 60 * 1000).valid) return 11;

    std::cout << "crowd structure PIT feature builder tests passed\n";
    return 0;
}
