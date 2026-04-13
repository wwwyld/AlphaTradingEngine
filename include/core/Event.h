#pragma once
#include <string>

enum class EventType {
    MARKET,     // 行情
    SIGNAL,     // 策略信号
    ORDER,      // 下单
    TRADE,      // 成交
    RISK        // 风控
};

struct Event {
    EventType type;

    std::string symbol;
    std::string action;

    double price = 0.0;
    double qty = 0.0;

    std::string timestamp;
};
