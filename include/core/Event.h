#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>

enum class EventType {
    MARKET, SIGNAL, ORDER, TRADE, RISK, RESEARCH, DECISION, FUNDING
};

inline std::string makeEventId() {
    static std::atomic<std::uint64_t> sequence{0};
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const auto nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
    return "evt-" + std::to_string(nanos) + "-" +
           std::to_string(sequence.fetch_add(1, std::memory_order_relaxed));
}

struct Event {
    EventType type{EventType::MARKET};
    std::string symbol;
    std::string action;
    double price = 0.0;
    double qty = 0.0;
    std::string timestamp;
    std::string eventId;
    std::string correlationId;
    std::uint32_t schemaVersion = 2;
    std::string source;
    std::string strategyId;
    std::string strategyVersion;
    double fee = 0.0;
};
