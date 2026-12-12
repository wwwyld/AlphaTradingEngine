#include "core/EngineStatusSnapshot.h"
#include "core/SystemStatusJson.h"

#include <iostream>
#include <string>

int main() {
    EngineStatusSnapshot snapshot;
    snapshot.lifecycle = EngineLifecycle::RUNNING;
    snapshot.mode = RunMode::PAPER;
    snapshot.marketDataConnected = true;
    snapshot.marketDataSource = "CSV replay";
    snapshot.executionGateway = "PaperExecutionGateway";
    snapshot.riskHalted = false;
    snapshot.observedAt = "2026-12-12T12:00:00Z";
    snapshot.lastError = "line one\nline two";

    const auto json = control::toSystemStatusJson(snapshot);
    const bool validFields =
        json.find("\"connected\":true") != std::string::npos &&
        json.find("\"engineRunning\":true") != std::string::npos &&
        json.find("\"mode\":\"PAPER\"") != std::string::npos &&
        json.find("\"marketDataConnected\":true") != std::string::npos &&
        json.find("\"executionGateway\":\"PaperExecutionGateway\"") != std::string::npos &&
        json.find("\"lastError\":\"line one\\nline two\"") != std::string::npos;
    if (!validFields) {
        std::cerr << "system status JSON contract failed: " << json << "\n";
        return 1;
    }
    std::cout << "control plane tests passed\n";
    return 0;
}
