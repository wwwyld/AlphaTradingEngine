#include "core/CircuitBreaker.h"
#include "core/Event.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
class AcceptTestSignature final : public IRecoveryAuthorizationVerifier {
public:
    bool verify(const RecoveryAuthorization& authorization) const override {
        return authorization.signature == "test-valid-signature";
    }
};

int testLatchAndRestart() {
    const std::string path = "test_circuit_breaker.state";
    std::filesystem::remove(path);
    {
        CircuitBreaker breaker(path);
        if (breaker.isHalted()) return 1;
        if (!breaker.halt("incident-1", "daily_loss_limit")) return 2;
        if (!breaker.isHalted()) return 3;
        if (breaker.halt("incident-2", "other")) return 4;
        const auto state = breaker.snapshot();
        if (state.incidentId != "incident-1" || state.reason != "daily_loss_limit") return 5;
    }
    {
        AcceptTestSignature verifier;
        CircuitBreaker recovered(path, &verifier);
        if (!recovered.isHalted()) return 6;
        if (recovered.snapshot().incidentId != "incident-1") return 7;
        if (recovered.authorizeRecovery({"wrong-id", "operator", "sha256:candidate", "report-1", "test-valid-signature"})) return 8;
        if (recovered.authorizeRecovery({"incident-1", "", "sha256:candidate", "report-1", "test-valid-signature"})) return 9;
        if (!recovered.isHalted()) return 10;
        if (!recovered.authorizeRecovery({"incident-1", "operator", "sha256:candidate", "report-1", "bad-signature"})) return 11;
        if (!recovered.isHalted()) return 12;
        if (!recovered.authorizeRecovery({"incident-1", "operator", "sha256:candidate", "report-1", "test-valid-signature"})) return 14;
        if (recovered.isHalted()) return 15;
    }
    {
        CircuitBreaker recoveredAgain(path);
        if (recoveredAgain.isHalted()) return 13;
    }
    std::filesystem::remove(path);
    return 0;
}

int testCorruptStateFailsClosed() {
    const std::string path = "test_circuit_breaker_corrupt.state";
    {
        std::ofstream out(path, std::ios::trunc);
        out << "not-a-valid-state\n";
    }
    bool rejected = false;
    try {
        CircuitBreaker breaker(path);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    std::filesystem::remove(path);
    return rejected ? 0 : 1;
}

int testEventIdentityAndBackwardCompatibility() {
    Event legacy{EventType::RISK, "BTCUSDT", "halt", 0.0, 0.0, "now"};
    if (legacy.schemaVersion != 1 || !legacy.eventId.empty()) return 1;
    const auto first = makeEventId();
    const auto second = makeEventId();
    return (!first.empty() && !second.empty() && first != second) ? 0 : 2;
}

int testInvalidHaltRejected() {
    const std::string path = "test_circuit_breaker_invalid.state";
    std::filesystem::remove(path);
    CircuitBreaker breaker(path);
    bool rejected = false;
    try {
        breaker.halt("", "reason");
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    std::filesystem::remove(path);
    return rejected && !breaker.isHalted() ? 0 : 1;
}
}

int main() {
    if (const int rc = testLatchAndRestart(); rc != 0) {
        std::cerr << "testLatchAndRestart failed: " << rc << "\n";
        return rc;
    }
    if (const int rc = testCorruptStateFailsClosed(); rc != 0) {
        std::cerr << "testCorruptStateFailsClosed failed: " << rc << "\n";
        return 20 + rc;
    }
    if (const int rc = testEventIdentityAndBackwardCompatibility(); rc != 0) {
        std::cerr << "testEventIdentityAndBackwardCompatibility failed: " << rc << "\\n";
        return 25 + rc;
    }
    if (const int rc = testInvalidHaltRejected(); rc != 0) {
        std::cerr << "testInvalidHaltRejected failed: " << rc << "\n";
        return 30 + rc;
    }
    std::cout << "all circuit breaker tests passed\n";
    return 0;
}
