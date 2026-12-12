#pragma once

#include <mutex>
#include <string>

enum class CircuitState {
    NORMAL,
    HALTED
};

struct CircuitSnapshot {
    CircuitState state = CircuitState::NORMAL;
    std::string incidentId;
    std::string reason;
    std::string approvedBy;
    std::string candidateHash;
    std::string validationReportId;
    std::string signature;

    bool halted() const noexcept { return state == CircuitState::HALTED; }
};

struct RecoveryAuthorization {
    std::string incidentId;
    std::string approvedBy;
    std::string candidateHash;
    std::string validationReportId;
    std::string signature;
};

class IRecoveryAuthorizationVerifier {
public:
    virtual ~IRecoveryAuthorizationVerifier() = default;
    virtual bool verify(const RecoveryAuthorization& authorization) const = 0;
};

class CircuitBreaker {
public:
    // A missing state file means first start. A malformed existing file fails startup.
    explicit CircuitBreaker(std::string stateFile,
                            const IRecoveryAuthorizationVerifier* recoveryVerifier = nullptr);

    CircuitBreaker(const CircuitBreaker&) = delete;
    CircuitBreaker& operator=(const CircuitBreaker&) = delete;

    // Latches the halt in the journal before returning. Repeated calls do not clear/replace it.
    bool halt(const std::string& incidentId, const std::string& reason);

    CircuitSnapshot snapshot() const;
    bool isHalted() const;

    // This is an audited recovery gate, not an authentication mechanism.
    // The caller must obtain RecoveryAuthorization from a trusted approval workflow.
    bool authorizeRecovery(const RecoveryAuthorization& authorization);

private:
    void persistLocked(const CircuitSnapshot& snapshot) const;
    void load();

    std::string stateFile_;
    const IRecoveryAuthorizationVerifier* recoveryVerifier_;
    mutable std::mutex mutex_;
    CircuitSnapshot snapshot_;
};
