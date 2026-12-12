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

    bool halted() const noexcept { return state == CircuitState::HALTED; }
};

struct RecoveryAuthorization {
    std::string incidentId;
    std::string approvedBy;
    std::string candidateHash;
    std::string validationReportId;
};

class CircuitBreaker {
public:
    // A missing state file means first start. A malformed existing file fails startup.
    explicit CircuitBreaker(std::string stateFile);

    CircuitBreaker(const CircuitBreaker&) = delete;
    CircuitBreaker& operator=(const CircuitBreaker&) = delete;

    // Latches the halt durably before returning. Repeated calls do not clear/replace it.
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
    mutable std::mutex mutex_;
    CircuitSnapshot snapshot_;
};
