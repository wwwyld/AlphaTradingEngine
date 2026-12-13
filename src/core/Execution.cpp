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
    if (s == "NEW") return OrderStatus::NEW;
    if (s == "PARTIALLY_FILLED") return OrderStatus::PARTIALLY_FILLED;
    if (s == "FILLED") return OrderStatus::FILLED;
    if (s == "CANCELED") return OrderStatus::CANCELED;
    if (s == "REJECTED") return OrderStatus::REJECTED;
    throw std::runtime_error("execution_state_contains_unknown_order_status");
}

void Execution::loadState() {
    namespace fs = std::filesystem;
    if (!fs::exists(stateFilePath)) return;
    std::ifstream input(stateFilePath);
    if (!input.is_open()) throw std::runtime_error("cannot_read_execution_state_file");

    std::unordered_map<long long, OrderRecord> loadedOrders;
    long long loadedNextOrderId = 0;
    double loadedPositionQty = 0.0;
    double loadedEntryPrice = 0.0;
    double loadedStopPrice = 0.0;
    bool sawMeta = false;
    std::string line;
    std::size_t lineNumber = 0;

    const auto parseNumber = [](const std::string& value, const char* field) {
        std::size_t consumed = 0;
        double parsed = 0.0;
        try { parsed = std::stod(value, &consumed); }
        catch (const std::exception&) { throw std::runtime_error(std::string("invalid_execution_state_") + field); }
        if (consumed != value.size() || !std::isfinite(parsed))
            throw std::runtime_error(std::string("invalid_execution_state_") + field);
        return parsed;
    };
    const auto split = [](const std::string& value) {
        std::vector<std::string> fields;
        std::stringstream stream(value);
        std::string field;
        while (std::getline(stream, field, ',')) fields.push_back(field);
        if (!value.empty() && value.back() == ',') fields.emplace_back();
        return fields;
    };

    while (std::getline(input, line)) {
        ++lineNumber;
        if (line.empty()) throw std::runtime_error("execution_state_contains_empty_record");
        const auto fields = split(line);
        if (fields[0] == "META") {
            if (sawMeta || (fields.size() != 4 && fields.size() != 5))
                throw std::runtime_error("execution_state_has_duplicate_or_malformed_meta");
            std::size_t consumed = 0;
            try { loadedNextOrderId = std::stoll(fields[1], &consumed); }
            catch (const std::exception&) { throw std::runtime_error("invalid_execution_state_next_order_id"); }
            if (consumed != fields[1].size() || loadedNextOrderId <= 0)
                throw std::runtime_error("invalid_execution_state_next_order_id");
            loadedPositionQty = parseNumber(fields[2], "position_qty");
            loadedEntryPrice = parseNumber(fields[3], "entry_price");
            loadedStopPrice = fields.size() == 5 && !fields[4].empty()
                ? parseNumber(fields[4], "active_stop") : 0.0;
            sawMeta = true;
        } else if (fields[0] == "ORDER") {
            if ((fields.size() != 9 && fields.size() != 10) || !sawMeta)
                throw std::runtime_error("execution_state_has_malformed_order");
            OrderRecord order;
            std::size_t consumed = 0;
            try { order.orderId = std::stoll(fields[1], &consumed); }
            catch (const std::exception&) { throw std::runtime_error("invalid_execution_state_order_id"); }
            if (consumed != fields[1].size() || order.orderId <= 0 ||
                loadedOrders.find(order.orderId) != loadedOrders.end())
                throw std::runtime_error("duplicate_or_invalid_execution_state_order_id");
            order.symbol = fields[2];
            order.side = fields[3];
            if (order.symbol.empty() || (order.side != "BUY" && order.side != "SELL"))
                throw std::runtime_error("invalid_execution_state_order_identity");
            order.originalQty = parseNumber(fields[4], "original_qty");
            order.filledQty = parseNumber(fields[5], "filled_qty");
            order.avgFillPrice = parseNumber(fields[6], "avg_fill_price");
            if (order.originalQty <= 0.0 || order.filledQty < 0.0 ||
                order.filledQty >= order.originalQty || order.avgFillPrice < 0.0)
                throw std::runtime_error("invalid_execution_state_order_quantities");
            order.status = statusFromString(fields[7]);
            if (order.status != OrderStatus::NEW && order.status != OrderStatus::PARTIALLY_FILLED)
                throw std::runtime_error("invalid_execution_state_open_order_status");
            if ((order.status == OrderStatus::NEW && order.filledQty > 1e-12) ||
                (order.status == OrderStatus::PARTIALLY_FILLED && order.filledQty <= 1e-12) ||
                (order.filledQty <= 1e-12 && order.avgFillPrice > 1e-12) ||
                (order.filledQty > 1e-12 && order.avgFillPrice <= 0.0))
                throw std::runtime_error("inconsistent_execution_state_order_fill_status");
            order.createdAt = fields[8];
            order.stopPrice = fields.size() == 10 && !fields[9].empty()
                ? parseNumber(fields[9], "order_stop") : 0.0;
            if (order.stopPrice < 0.0) throw std::runtime_error("invalid_execution_state_order_stop");
            loadedOrders.emplace(order.orderId, std::move(order));
        } else {
            throw std::runtime_error("execution_state_contains_unknown_record");
        }
    }
    if (!input.eof()) throw std::runtime_error("execution_state_read_failed");
    if (!sawMeta) throw std::runtime_error("execution_state_missing_meta");
    long long maxOrderId = 0;
    for (const auto& item : loadedOrders) maxOrderId = std::max(maxOrderId, item.first);
    if (loadedNextOrderId <= maxOrderId)
        throw std::runtime_error("execution_state_next_order_id_not_monotonic");
    if (std::abs(loadedPositionQty) <= 1e-12) {
        if (std::abs(loadedEntryPrice) > 1e-12 || std::abs(loadedStopPrice) > 1e-12)
            throw std::runtime_error("flat_execution_state_has_entry_or_stop");
    } else if (loadedEntryPrice <= 0.0 || loadedStopPrice <= 0.0) {
        throw std::runtime_error("open_execution_state_missing_entry_or_protective_stop");
    }

    nextOrderId = loadedNextOrderId;
    netPositionQty = loadedPositionQty;
    avgEntryPriceOpen = loadedEntryPrice;
    activeStopPriceOpen = loadedStopPrice;
    orders = std::move(loadedOrders);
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
    if (error) throw std::runtime_error("cannot_atomically_replace_execution_state_file");
}
