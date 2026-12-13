#pragma once
#include "core/Event.h"
#include "core/Signal.h"
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>
enum class OrderStatus { NEW, PARTIALLY_FILLED, FILLED, CANCELED, REJECTED };
struct ExchangeOrderReport {
    long long orderId = 0;
    std::string symbol;
    std::string side;
    double filledQty = 0.0;
    double avgFillPrice = 0.0;
    OrderStatus status = OrderStatus::NEW;
};
struct OrderRecord {
    long long orderId = 0;
    std::string symbol;
    std::string side;
    double originalQty = 0.0;
    double filledQty = 0.0;
    double avgFillPrice = 0.0;
    OrderStatus status = OrderStatus::NEW;
    std::string createdAt;
    double stopPrice = 0.0;
};
struct ExecutionReport {
    Event orderEvent;
    Event tradeEvent;
    double realizedPnl = 0.0;
    double positionQtyAfter = 0.0;
    double avgEntryPriceAfter = 0.0;
    long long orderId = 0;
    OrderStatus orderStatus = OrderStatus::NEW;
    double feePaid = 0.0;
};
class Execution {
public:
    explicit Execution(const std::string& stateFilePath = "runtime/execution_state.csv");
    ExecutionReport submitOrder(const Signal& signal, const std::string& timestamp, const std::string& traceId = "");
    ExecutionReport onFill(long long orderId, double fillQty, double fillPrice, const std::string& timestamp);
    Event cancelOrder(long long orderId, const std::string& timestamp);
    Event rejectOrder(long long orderId, const std::string& reason, const std::string& timestamp);
    std::vector<Event> reconcileWithExchangeReports(const std::vector<ExchangeOrderReport>& reports,
                                                    const std::string& timestamp);
    double positionQty() const;
    double avgEntryPrice() const;
    double activeStopPrice() const;
    std::vector<OrderRecord> openOrders() const;
private:
    void loadState();
    void saveState() const;
    static std::string statusToString(OrderStatus s);
    static OrderStatus statusFromString(const std::string& s);
    std::string stateFilePath;
    long long nextOrderId;
    double netPositionQty;
    double avgEntryPriceOpen;
    double activeStopPriceOpen;
    std::unordered_map<long long, OrderRecord> orders;
};

inline bool isProtectiveStopTriggered(double positionQty, double stopPrice, double markPrice) {
    if (!std::isfinite(positionQty) || !std::isfinite(stopPrice) ||
        !std::isfinite(markPrice) || positionQty == 0.0 || stopPrice <= 0.0 || markPrice <= 0.0)
        return false;
    return positionQty > 0.0 ? markPrice <= stopPrice : markPrice >= stopPrice;
}
