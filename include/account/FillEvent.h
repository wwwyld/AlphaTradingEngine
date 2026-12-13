#pragma once
#include "../core/Event.h"
#include <cstdint>
#include <optional>
#include <string>
namespace account {
struct FillEvent {
    std::string orderId;
    std::string symbol;
    double quantity = 0.0;
    double price = 0.0;
    bool isBuy = true;
    std::int64_t timestamp = 0;
    double fee = 0.0;
};
inline std::optional<FillEvent> toFillEvent(const ::Event& event) {
    const auto separator = event.action.find('|');
    const auto side = event.action.substr(0, separator);
    const bool isBuy = side == "BUY" || side == "buy";
    const bool isSell = side == "SELL" || side == "sell";
    if (!isBuy && !isSell) return std::nullopt;
    FillEvent fill;
    fill.symbol = event.symbol;
    fill.quantity = event.qty;
    fill.price = event.price;
    fill.isBuy = isBuy;
    fill.fee = event.fee;
    const auto idMarker = event.action.find("id=");
    if (idMarker != std::string::npos) {
        const auto idStart = idMarker + 3;
        const auto idEnd = event.action.find('|', idStart);
        fill.orderId = event.action.substr(idStart, idEnd - idStart);
    }
    return fill;
}
}
