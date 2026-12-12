#pragma once

#include "core/RunMode.h"
#include <cstdint>
#include <string>

enum class EngineLifecycle {
    STOPPED,
    STARTING,
    RUNNING,
    STOPPING,
    FAILED
};

inline const char* engineLifecycleName(EngineLifecycle state) noexcept {
    switch (state) {
        case EngineLifecycle::STOPPED: return "STOPPED";
        case EngineLifecycle::STARTING: return "STARTING";
        case EngineLifecycle::RUNNING: return "RUNNING";
        case EngineLifecycle::STOPPING: return "STOPPING";
        case EngineLifecycle::FAILED: return "FAILED";
    }
    return "FAILED";
}

inline const char* engineRunModeName(RunMode mode) noexcept {
    switch (mode) {
        case RunMode::PAPER: return "PAPER";
        case RunMode::SHADOW: return "SHADOW";
        case RunMode::LIVE_READONLY: return "LIVE_READONLY";
        case RunMode::LIVE_TRADE: return "LIVE_TRADE";
    }
    return "UNKNOWN";
}

// Immutable value copied across the engine/control-plane boundary.
struct EngineStatusSnapshot {
    EngineLifecycle lifecycle = EngineLifecycle::STOPPED;
    RunMode mode = RunMode::PAPER;
    std::string engineVersion = "0.1.0";
    bool marketDataConnected = false;
    std::string marketDataSource = "UNKNOWN";
    std::string executionGateway = "UNKNOWN";
    bool riskHalted = false;
    std::string observedAt;
    std::string lastError;
    std::uint64_t ordersSubmitted = 0;
    std::uint64_t ordersDenied = 0;
    std::uint64_t riskRejections = 0;
    double averageSubmitLatencyMs = 0.0;
};
