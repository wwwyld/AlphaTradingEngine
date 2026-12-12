#include "core/CircuitBreaker.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <utility>

CircuitBreaker::CircuitBreaker(std::string stateFile)
    : stateFile_(std::move(stateFile)) {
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
    std::string magic;
    std::string state;
    CircuitSnapshot loaded;
    if (!input || !std::getline(input, magic) || magic != "ALPHA_CIRCUIT_BREAKER_V1" ||
        !std::getline(input, state) ||
        !(input >> std::quoted(loaded.incidentId) >> std::quoted(loaded.reason))) {
        throw std::runtime_error("circuit breaker state is corrupt; refusing startup");
    }

    if (state == "HALTED") {
        loaded.state = CircuitState::HALTED;
        if (loaded.incidentId.empty() || loaded.reason.empty()) {
            throw std::runtime_error("halted circuit breaker state is incomplete; refusing startup");
        }
    } else if (state == "NORMAL") {
        loaded.state = CircuitState::NORMAL;
        loaded.incidentId.clear();
        loaded.reason.clear();
    } else {
        throw std::runtime_error("unknown circuit breaker state; refusing startup");
    }
    snapshot_ = std::move(loaded);
}

void CircuitBreaker::persistLocked(const CircuitSnapshot& snapshot) const {
    namespace fs = std::filesystem;
    const fs::path target(stateFile_);
    const fs::path temporary = target.string() + ".tmp";

    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path());
    }

    {
        std::ofstream output(temporary, std::ios::trunc);
        if (!output) {
            throw std::runtime_error("cannot create circuit breaker state file");
        }
        output << "ALPHA_CIRCUIT_BREAKER_V1\n"
               << (snapshot.halted() ? "HALTED" : "NORMAL") << "\n"
               << std::quoted(snapshot.incidentId) << " "
               << std::quoted(snapshot.reason) << "\n";
        output.flush();
        if (!output) {
            throw std::runtime_error("cannot persist circuit breaker state");
        }
    }

    std::error_code ec;
    fs::rename(temporary, target, ec);
    if (ec) {
        // Windows does not replace an existing destination with rename().
        fs::remove(target, ec);
        ec.clear();
        fs::rename(temporary, target, ec);
    }
    if (ec) {
        fs::remove(temporary);
        throw std::runtime_error("cannot atomically replace circuit breaker state: " + ec.message());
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

    std::lock_guard<std::mutex> lock(mutex_);
    if (!snapshot_.halted() || authorization.incidentId != snapshot_.incidentId) {
        return false;
    }

    CircuitSnapshot next;
    next.state = CircuitState::NORMAL;
    persistLocked(next);
    snapshot_ = std::move(next);
    return true;
}
