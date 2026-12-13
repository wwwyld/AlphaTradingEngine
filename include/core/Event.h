#pragma once
#include <string>

enum class EventType {
    MARKET,     // 行情
    SIGNAL,     // 策略信号
    ORDER,      // 下单
    TRADE,      // 成交
    RISK,       // 风控
    RESEARCH,   // 研究实验
    DECISION    // AI/系统决策
};

struct Event {
    EventType type;

    std::string symbol;
    std::string action;

    double price = 0.0;
    double qty = 0.0;

    std::string timestamp;
    double fee = 0.0;
    // True when the component producing this event has already applied the fill
    // to the account ledger. Subscribers must treat it as telemetry, not a new fill.
    bool accountApplied = false;
};
