#include "core/CircuitBreaker.h"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <utility>

CircuitBreaker::CircuitBreaker(std::string stateFile,
                               const IRecoveryAuthorizationVerifier* recoveryVerifier)
    : stateFile_(std::move(stateFile)), recoveryVerifier_(recoveryVerifier) {
    if (stateFile_.empty()) {
        throw std::invalid_argument("circuit breaker state file must not be empty");
    }
    load();
}

void CircuitBreaker::load() {
    namespace fs = std::filesystem;
    if (!fs::exists(stateFile_)) {
        snapshot_ = CircuitSnapshot{};
        return;
    }

    std::ifstream input(stateFile_);
    if (!input) {
        throw std::runtime_error("cannot read circuit breaker journal; refusing startup");
    }

    CircuitSnapshot latest;
    std::string line;
    bool sawRecord = false;
    while (std::getline(input, line)) {
        if (line.empty()) {
            throw std::runtime_error("empty circuit breaker journal record; refusing startup");
        }
        std::istringstream record(line);
        std::string magic;
        std::string state;
        CircuitSnapshot parsed;
        if (!(record >> magic >> state >> std::quoted(parsed.incidentId) >>
              std::quoted(parsed.reason) >> std::quoted(parsed.approvedBy) >>
              std::quoted(parsed.candidateHash) >> std::quoted(parsed.validationReportId) >> std::quoted(parsed.signature))) {
            throw std::runtime_error("circuit breaker journal is corrupt; refusing startup");
        }
        std::string extra;
        if (record >> extra || magic != "ALPHA_CIRCUIT_BREAKER_V1") {
            throw std::runtime_error("circuit breaker journal record is invalid; refusing startup");
        }

        if (state == "HALTED") {
            parsed.state = CircuitState::HALTED;
            if (parsed.incidentId.empty() || parsed.reason.empty()) {
                throw std::runtime_error("halted journal record is incomplete; refusing startup");
            }
        } else if (state == "NORMAL") {
            parsed.state = CircuitState::NORMAL;
            if (parsed.approvedBy.empty() || parsed.candidateHash.empty() ||
                parsed.validationReportId.empty() || parsed.signature.empty()) {
                throw std::runtime_error("recovery journal record lacks approval evidence; refusing startup");
            }
        } else {
            throw std::runtime_error("unknown circuit breaker journal state; refusing startup");
        }
        latest = std::move(parsed);
        sawRecord = true;
    }

    if (!input.eof() || !sawRecord) {
        throw std::runtime_error("circuit breaker journal is incomplete; refusing startup");
    }
    snapshot_ = std::move(latest);
}

void CircuitBreaker::persistLocked(const CircuitSnapshot& snapshot) const {
    namespace fs = std::filesystem;
    const fs::path target(stateFile_);
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path());
    }

    // Append-only journal avoids a remove-then-rename window on Windows.
    // Any torn/corrupt final record causes startup to fail closed.
    std::ofstream output(stateFile_, std::ios::app);
    if (!output) {
        throw std::runtime_error("cannot open circuit breaker journal");
    }
    output << "ALPHA_CIRCUIT_BREAKER_V1 "
           << (snapshot.halted() ? "HALTED" : "NORMAL") << " "
           << std::quoted(snapshot.incidentId) << " "
           << std::quoted(snapshot.reason) << " "
           << std::quoted(snapshot.approvedBy) << " "
           << std::quoted(snapshot.candidateHash) << " "
           << std::quoted(snapshot.validationReportId) << " "
           << std::quoted(snapshot.signature) << "\n";
    output.flush();
    if (!output) {
        throw std::runtime_error("cannot append circuit breaker journal");
    }
}

bool CircuitBreaker::halt(const std::string& incidentId, const std::string& reason) {
    if (incidentId.empty() || reason.empty()) {
        throw std::invalid_argument("incident id and halt reason are required");
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (snapshot_.halted()) {
        return false;
    }

    CircuitSnapshot next;
    next.state = CircuitState::HALTED;
    next.incidentId = incidentId;
    next.reason = reason;
    persistLocked(next);
    snapshot_ = std::move(next);
    return true;
}

CircuitSnapshot CircuitBreaker::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_;
}

bool CircuitBreaker::isHalted() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_.halted();
}

bool CircuitBreaker::authorizeRecovery(const RecoveryAuthorization& authorization) {
    if (authorization.incidentId.empty() || authorization.approvedBy.empty() ||
        authorization.candidateHash.empty() || authorization.validationReportId.empty()) {
        return false;
    }

    if (recoveryVerifier_ == nullptr || !recoveryVerifier_->verify(authorization)) {
        return false;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (!snapshot_.halted() || authorization.incidentId != snapshot_.incidentId) {
        return false;
    }

    CircuitSnapshot next;
    next.state = CircuitState::NORMAL;
    next.approvedBy = authorization.approvedBy;
    next.candidateHash = authorization.candidateHash;
    next.validationReportId = authorization.validationReportId;
    next.signature = authorization.signature;
    persistLocked(next);
    snapshot_ = std::move(next);
    return true;
}
