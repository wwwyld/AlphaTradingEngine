#include "core/SystemStatusJson.h"

#include <iomanip>
#include <cmath>
#include <sstream>

namespace {
std::string escapeJson(const std::string& value) {
    std::ostringstream out;
    for (unsigned char ch : value) {
        switch (ch) {
            case '"': out << "\\\""; break;
            case '\\': out << "\\\\"; break;
            case '\b': out << "\\b"; break;
            case '\f': out << "\\f"; break;
            case '\n': out << "\\n"; break;
            case '\r': out << "\\r"; break;
            case '\t': out << "\\t"; break;
            default:
                if (ch < 0x20) {
                    out << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                        << static_cast<unsigned int>(ch) << std::dec;
                } else {
                    out << static_cast<char>(ch);
                }
        }
    }
    return out.str();
}

const char* jsonBool(bool value) noexcept {
    return value ? "true" : "false";
}
}

namespace control {
std::string toSystemStatusJson(const EngineStatusSnapshot& snapshot) {
    std::ostringstream out;
    out << std::setprecision(15)
        << "{"
        << "\"connected\":" << jsonBool(true) << ","
        << "\"engineRunning\":" << jsonBool(snapshot.lifecycle == EngineLifecycle::RUNNING) << ","
        << "\"lifecycle\":\"" << engineLifecycleName(snapshot.lifecycle) << "\","
        << "\"mode\":\"" << engineRunModeName(snapshot.mode) << "\","
        << "\"engineVersion\":\"" << escapeJson(snapshot.engineVersion) << "\","
        << "\"marketDataConnected\":" << jsonBool(snapshot.marketDataConnected) << ","
        << "\"marketDataSource\":\"" << escapeJson(snapshot.marketDataSource) << "\","
        << "\"executionGateway\":\"" << escapeJson(snapshot.executionGateway) << "\","
        << "\"riskHalted\":" << jsonBool(snapshot.riskHalted) << ","
        << "\"observedAt\":\"" << escapeJson(snapshot.observedAt) << "\","
        << "\"ordersSubmitted\":" << snapshot.ordersSubmitted << ","
        << "\"ordersDenied\":" << snapshot.ordersDenied << ","
        << "\"riskRejections\":" << snapshot.riskRejections << ","
        << "\"averageSubmitLatencyMs\":" << (std::isfinite(snapshot.averageSubmitLatencyMs) && snapshot.averageSubmitLatencyMs >= 0.0 ? snapshot.averageSubmitLatencyMs : 0.0)
        << "}";
    return out.str();
}
}
