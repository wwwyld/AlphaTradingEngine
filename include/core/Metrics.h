#pragma once

struct EngineMetrics {
    int ordersSubmitted = 0;
    int ordersDenied = 0;
    int riskRejections = 0;
    double totalSubmitLatencyMs = 0.0;

    double avgSubmitLatencyMs() const {
        return ordersSubmitted == 0 ? 0.0 : totalSubmitLatencyMs / static_cast<double>(ordersSubmitted);
    }
};
