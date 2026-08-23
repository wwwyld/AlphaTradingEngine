#pragma once

#include <string>

enum class EventType {
    MARKET_DATA,
    SIGNAL_GENERATED,
    ORDER_REQUEST,
    ORDER_UPDATE,
    TRADE_EXECUTED,
    ACCOUNT_UPDATE,
    RISK_ALERT,

    // backward compatibility for existing engine flow
    MARKET = MARKET_DATA,
    SIGNAL = SIGNAL_GENERATED,
    ORDER = ORDER_REQUEST,
    TRADE = TRADE_EXECUTED,
    RISK = RISK_ALERT
};

struct Event {
    EventType type;

    std::string eventId;
    std::string source;

    std::string symbol;
    std::string strategyId;

    std::string orderId;
    std::string tradeId;

    double price = 0.0;
    double quantity = 0.0;

    std::string timestamp;
};
