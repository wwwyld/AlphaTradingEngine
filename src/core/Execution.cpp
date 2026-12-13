#include "core/Execution.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

Execution::Execution(const std::string& stateFilePath)
    : stateFilePath(stateFilePath), nextOrderId(1), netPositionQty(0.0), avgEntryPriceOpen(0.0), activeStopPriceOpen(0.0) {
    loadState();
}

ExecutionReport Execution::submitOrder(const Signal& signal, const std::string& timestamp, const std::string& traceId) {
    if (signal.symbol.empty() ||
        (signal.action != SignalAction::BUY && signal.action != SignalAction::SELL) ||
        !std::isfinite(signal.qty) || signal.qty <= 0.0) {
        ExecutionReport rejected;
        rejected.orderEvent.type = EventType::RISK;
        rejected.orderEvent.symbol = signal.symbol;
        rejected.orderEvent.action = "invalid order: symbol, side, and finite positive quantity are required";
        rejected.orderEvent.timestamp = timestamp;
        rejected.tradeEvent = rejected.orderEvent;
        return rejected;
    }

    OrderRecord rec;
    rec.orderId = nextOrderId++;
    rec.symbol = signal.symbol;
    rec.side = (signal.action == SignalAction::BUY) ? "BUY" : "SELL";
    rec.originalQty = signal.qty;
    rec.createdAt = timestamp;
    rec.stopPrice = std::isfinite(signal.stopPrice) && signal.stopPrice > 0.0 ? signal.stopPrice : 0.0;
    rec.status = OrderStatus::NEW;

    orders[rec.orderId] = rec;
    saveState();

    ExecutionReport report;
    report.orderId = rec.orderId;
    report.orderStatus = OrderStatus::NEW;
    report.positionQtyAfter = netPositionQty;
    report.avgEntryPriceAfter = avgEntryPriceOpen;

    report.orderEvent.type = EventType::ORDER;
    report.orderEvent.symbol = rec.symbol;
    report.orderEvent.action = rec.side + "|NEW|id=" + std::to_string(rec.orderId) + (traceId.empty() ? "" : "|traceId=" + traceId);
    report.orderEvent.price = 0.0;
    report.orderEvent.qty = rec.originalQty;
    report.orderEvent.timestamp = timestamp;

    report.tradeEvent.type = EventType::TRADE;
    report.tradeEvent.symbol = rec.symbol;
    report.tradeEvent.action = "NONE|id=" + std::to_string(rec.orderId);
    report.tradeEvent.price = 0.0;
    report.tradeEvent.qty = 0.0;
    report.tradeEvent.timestamp = timestamp;
    return report;
}

ExecutionReport Execution::onFill(long long orderId, double fillQty, double fillPrice, const std::string& timestamp) {
    ExecutionReport report;
    auto it = orders.find(orderId);
    if (it == orders.end() || !std::isfinite(fillQty) || !std::isfinite(fillPrice) ||
        fillQty <= 0.0 || fillPrice <= 0.0) {
        report.orderEvent.type = EventType::RISK;
        report.orderEvent.action = "invalid fill report";
        report.tradeEvent.type = EventType::RISK;
        report.tradeEvent.action = "invalid fill report";
        return report;
    }

    auto& order = it->second;
    const double remainingQty = order.originalQty - order.filledQty;
    if (fillQty > remainingQty + 1e-12) {
        report.orderEvent.type = EventType::RISK;
        report.orderEvent.action = "overfill rejected";
        report.tradeEvent.type = EventType::RISK;
        report.tradeEvent.action = "overfill rejected";
        return report;
    }
    const double fill = std::min(fillQty, remainingQty);
    if (fill <= 0.0) {
        report.orderEvent.type = EventType::RISK;
        report.orderEvent.action = "overfill rejected";
        report.tradeEvent.type = EventType::RISK;
        report.tradeEvent.action = "overfill rejected";
        return report;
    }

    const double side = (order.side == "BUY") ? 1.0 : -1.0;
    const double oldPos = netPositionQty;
    double realizedPnl = 0.0;

    if (oldPos == 0.0 || (oldPos > 0 && side > 0) || (oldPos < 0 && side < 0)) {
        const double oldAbs = std::abs(oldPos);
        const double newAbs = oldAbs + fill;
        avgEntryPriceOpen = (oldAbs == 0.0)
                                ? fillPrice
                                : ((avgEntryPriceOpen * oldAbs) + (fillPrice * fill)) / newAbs;
        netPositionQty = oldPos + side * fill;
    } else {
        const double closingQty = std::min(std::abs(oldPos), fill);
        const double posSign = (oldPos > 0) ? 1.0 : -1.0;
        realizedPnl = (fillPrice - avgEntryPriceOpen) * closingQty * posSign;

        netPositionQty = oldPos + side * fill;
        if (netPositionQty == 0.0) {
            avgEntryPriceOpen = 0.0;
        } else if ((oldPos > 0 && netPositionQty < 0) || (oldPos < 0 && netPositionQty > 0)) {
            avgEntryPriceOpen = fillPrice;
        }
    }

    if (netPositionQty == 0.0) {
        activeStopPriceOpen = 0.0;
    } else if (oldPos == 0.0 || oldPos * netPositionQty < 0.0) {
        activeStopPriceOpen = order.stopPrice;
    } else if (order.stopPrice > 0.0) {
        if (netPositionQty > 0.0)
            activeStopPriceOpen = activeStopPriceOpen > 0.0
                ? std::max(activeStopPriceOpen, order.stopPrice) : order.stopPrice;
        else
            activeStopPriceOpen = activeStopPriceOpen > 0.0
                ? std::min(activeStopPriceOpen, order.stopPrice) : order.stopPrice;
    }

    const double prevFilled = order.filledQty;
    order.filledQty += fill;
    order.avgFillPrice = (prevFilled == 0.0)
                             ? fillPrice
                             : ((order.avgFillPrice * prevFilled) + (fillPrice * fill)) / order.filledQty;

    order.status = (order.filledQty + 1e-12 >= order.originalQty)
                       ? OrderStatus::FILLED
                       : OrderStatus::PARTIALLY_FILLED;

    report.orderId = order.orderId;
    report.orderStatus = order.status;
    report.realizedPnl = realizedPnl;
    report.positionQtyAfter = netPositionQty;
    report.avgEntryPriceAfter = avgEntryPriceOpen;

    report.orderEvent.type = EventType::ORDER;
    report.orderEvent.symbol = order.symbol;
    report.orderEvent.action = order.side + "|" + statusToString(order.status) + "|id=" + std::to_string(order.orderId);
    report.orderEvent.price = order.avgFillPrice;
    report.orderEvent.qty = order.filledQty;
    report.orderEvent.timestamp = timestamp;

    report.tradeEvent.type = EventType::TRADE;
    report.tradeEvent.symbol = order.symbol;
    report.tradeEvent.action = order.side + "|id=" + std::to_string(order.orderId);
    report.tradeEvent.price = fillPrice;
    report.tradeEvent.qty = fill;
    report.tradeEvent.timestamp = timestamp;

    if (order.status == OrderStatus::FILLED) {
        orders.erase(it);
    }

    saveState();
    return report;
}

Event Execution::cancelOrder(long long orderId, const std::string& timestamp) {
    Event e;
    e.type = EventType::ORDER;
    auto it = orders.find(orderId);
    if (it == orders.end()) {
        e.action = "CANCEL_REJECT|id=" + std::to_string(orderId);
        e.timestamp = timestamp;
        return e;
    }

    it->second.status = OrderStatus::CANCELED;
    e.symbol = it->second.symbol;
    e.action = it->second.side + "|CANCELED|id=" + std::to_string(orderId);
    e.qty = it->second.filledQty;
    e.price = it->second.avgFillPrice;
    e.timestamp = timestamp;

    orders.erase(it);
    saveState();
    return e;
}

Event Execution::rejectOrder(long long orderId, const std::string& reason, const std::string& timestamp) {
    Event e;
    e.type = EventType::ORDER;
    auto it = orders.find(orderId);
    if (it == orders.end()) {
        e.action = "REJECT_UNKNOWN|id=" + std::to_string(orderId);
        e.timestamp = timestamp;
        return e;
    }

    it->second.status = OrderStatus::REJECTED;
    e.symbol = it->second.symbol;
    e.action = it->second.side + "|REJECTED|id=" + std::to_string(orderId) + "|" + reason;
    e.qty = it->second.filledQty;
    e.price = it->second.avgFillPrice;
    e.timestamp = timestamp;

    orders.erase(it);
    saveState();
    return e;
}

std::vector<Event> Execution::reconcileWithExchangeReports(const std::vector<ExchangeOrderReport>& reports,
                                                           const std::string& timestamp) {
    std::vector<Event> events;
    for (const auto& r : reports) {
        auto it = orders.find(r.orderId);
        if (it == orders.end()) {
            Event e;
            e.type = EventType::RISK;
            e.symbol = r.symbol;
            e.action = "reconcile_unknown_order|id=" + std::to_string(r.orderId);
            e.timestamp = timestamp;
            events.push_back(e);
            continue;
        }

        if (r.status == OrderStatus::CANCELED) {
            events.push_back(cancelOrder(r.orderId, timestamp));
            continue;
        }
        if (r.status == OrderStatus::REJECTED) {
            events.push_back(rejectOrder(r.orderId, "exchange_reject", timestamp));
            continue;
        }

        const double localFilled = it->second.filledQty;
        if (r.filledQty > localFilled + 1e-12) {
            const double delta = r.filledQty - localFilled;
            auto fillReport = onFill(r.orderId, delta, r.avgFillPrice, timestamp);
            events.push_back(fillReport.orderEvent);
            events.push_back(fillReport.tradeEvent);
        }
    }
    return events;
}

double Execution::positionQty() const {
    return netPositionQty;
}

double Execution::avgEntryPrice() const {
    return avgEntryPriceOpen;
}

double Execution::activeStopPrice() const {
    return activeStopPriceOpen;
}

std::vector<OrderRecord> Execution::openOrders() const {
    std::vector<OrderRecord> out;
    out.reserve(orders.size());
    for (const auto& kv : orders) {
        out.push_back(kv.second);
    }
    return out;
}

std::string Execution::statusToString(OrderStatus s) {
    switch (s) {
        case OrderStatus::NEW: return "NEW";
        case OrderStatus::PARTIALLY_FILLED: return "PARTIALLY_FILLED";
        case OrderStatus::FILLED: return "FILLED";
        case OrderStatus::CANCELED: return "CANCELED";
        case OrderStatus::REJECTED: return "REJECTED";
    }
    return "NEW";
}

OrderStatus Execution::statusFromString(const std::string& s) {
    if (s == "PARTIALLY_FILLED") return OrderStatus::PARTIALLY_FILLED;
    if (s == "FILLED") return OrderStatus::FILLED;
    if (s == "CANCELED") return OrderStatus::CANCELED;
    if (s == "REJECTED") return OrderStatus::REJECTED;
    return OrderStatus::NEW;
}

void Execution::loadState() {
    if (!std::filesystem::exists(stateFilePath)) return;
    std::ifstream ifs(stateFilePath);
    if (!ifs.is_open()) throw std::runtime_error("cannot_read_execution_state_file");

    orders.clear();

    std::string line;
    while (std::getline(ifs, line)) {
        if (line.rfind("META,", 0) == 0) {
            std::stringstream ss(line);
            std::string tag, sid, sqty, sprice, sstop;
            std::getline(ss, tag, ',');
            std::getline(ss, sid, ',');
            std::getline(ss, sqty, ',');
            std::getline(ss, sprice, ',');
            std::getline(ss, sstop, ',');
            nextOrderId = std::stoll(sid);
            netPositionQty = std::stod(sqty);
            avgEntryPriceOpen = std::stod(sprice);
            activeStopPriceOpen = sstop.empty() ? 0.0 : std::stod(sstop);
            continue;
        }
        if (line.rfind("ORDER,", 0) == 0) {
            std::stringstream ss(line);
            std::string tag;
            OrderRecord rec;
            std::string status;
            std::getline(ss, tag, ',');
            std::string id;
            std::getline(ss, id, ',');
            std::getline(ss, rec.symbol, ',');
            std::getline(ss, rec.side, ',');
            std::string oq, fq, ap;
            std::getline(ss, oq, ',');
            std::getline(ss, fq, ',');
            std::getline(ss, ap, ',');
            std::getline(ss, status, ',');
            std::getline(ss, rec.createdAt, ',');
            std::string stop;
            std::getline(ss, stop, ',');

            rec.stopPrice = stop.empty() ? 0.0 : std::stod(stop);
            rec.orderId = std::stoll(id);
            rec.originalQty = std::stod(oq);
            rec.filledQty = std::stod(fq);
            rec.avgFillPrice = std::stod(ap);
            rec.status = statusFromString(status);
            orders[rec.orderId] = rec;
        }
    }
}

void Execution::saveState() const {
    const std::filesystem::path target(stateFilePath);
    if (!target.parent_path().empty())
        std::filesystem::create_directories(target.parent_path());
    const std::string temporary = stateFilePath + ".tmp";
    {
        std::ofstream output(temporary, std::ios::trunc);
        if (!output.is_open()) throw std::runtime_error("cannot_open_execution_state_temp_file");
        output << std::setprecision(17) << "META," << nextOrderId << "," << netPositionQty
               << "," << avgEntryPriceOpen << "," << activeStopPriceOpen << "\n";
        for (const auto& kv : orders) {
            const auto& order = kv.second;
            output << "ORDER," << order.orderId << "," << order.symbol << "," << order.side << ","
                   << order.originalQty << "," << order.filledQty << "," << order.avgFillPrice << ","
                   << statusToString(order.status) << "," << order.createdAt << "," << order.stopPrice << "\n";
        }
        output.flush();
        if (!output) throw std::runtime_error("cannot_flush_execution_state_temp_file");
    }
    std::error_code error;
    std::filesystem::rename(temporary, target, error);
    if (error) {
        std::filesystem::remove(target, error);
        error.clear();
        std::filesystem::rename(temporary, target, error);
    }
    if (error) throw std::runtime_error("cannot_atomically_replace_execution_state_file");
}
