#include "core/Execution.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <stdexcept>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
std::vector<std::string> splitCsv(const std::string& line) {
    std::vector<std::string> fields;
    std::stringstream stream(line);
    std::string field;
    while (std::getline(stream, field, ',')) fields.push_back(field);
    return fields;
}

long long parseInteger(const std::string& value) {
    std::size_t used = 0;
    const auto parsed = std::stoll(value, &used);
    if (used != value.size()) throw std::runtime_error("invalid integer field");
    return parsed;
}

double parseNumber(const std::string& value) {
    std::size_t used = 0;
    const auto parsed = std::stod(value, &used);
    if (used != value.size() || !std::isfinite(parsed))
        throw std::runtime_error("invalid numeric field");
    return parsed;
}
}


Execution::Execution(const std::string& stateFilePath)
    : stateFilePath(stateFilePath), nextOrderId(1), netPositionQty(0.0), avgEntryPriceOpen(0.0) {
    loadState();
}

ExecutionReport Execution::submitOrder(const Signal& signal, const std::string& timestamp, const std::string& traceId) {
    OrderRecord rec;
    rec.orderId = nextOrderId++;
    rec.symbol = signal.symbol;
    rec.side = (signal.action == SignalAction::BUY) ? "BUY" : "SELL";
    rec.originalQty = signal.qty;
    rec.createdAt = timestamp;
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

ExecutionReport Execution::onFill(long long orderId, double fillQty, double fillPrice, const std::string& timestamp, double fee) {
    ExecutionReport report;
    auto it = orders.find(orderId);
    if (it == orders.end() || !std::isfinite(fillQty) || !std::isfinite(fillPrice) || !std::isfinite(fee) || fillQty <= 0.0 || fillPrice <= 0.0 || fee < 0.0) {
        report.orderEvent.type = EventType::RISK;
        report.orderEvent.action = "invalid fill report";
        report.tradeEvent.type = EventType::RISK;
        report.tradeEvent.action = "invalid fill report";
        return report;
    }

    auto& order = it->second;
    const double fill = std::min(fillQty, order.originalQty - order.filledQty);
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
    report.tradeEvent.fee = fee;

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
    throw std::runtime_error("unknown execution order status");
}

void Execution::loadState() {
    std::ifstream ifs(stateFilePath, std::ios::binary);
    if (!ifs.is_open()) {
        if (std::filesystem::exists(stateFilePath))
            throw std::runtime_error("execution state file exists but cannot be opened");
        return;
    }

    orders.clear();
    bool sawMeta = false;
    std::string line;
    long long maxOrderId = 0;
    try {
        while (std::getline(ifs, line)) {
            if (line.empty()) throw std::runtime_error("empty execution journal record");
            const auto fields = splitCsv(line);
            if (fields[0] == "META") {
                if (sawMeta || fields.size() != 4)
                    throw std::runtime_error("duplicate or malformed execution META record");
                nextOrderId = parseInteger(fields[1]);
                netPositionQty = parseNumber(fields[2]);
                avgEntryPriceOpen = parseNumber(fields[3]);
                if (nextOrderId < 1 || avgEntryPriceOpen < 0.0 ||
                    (std::abs(netPositionQty) < 1e-12 && avgEntryPriceOpen != 0.0) ||
                    (std::abs(netPositionQty) >= 1e-12 && avgEntryPriceOpen <= 0.0))
                    throw std::runtime_error("execution META violates position invariants");
                sawMeta = true;
            } else if (fields[0] == "ORDER") {
                if (!sawMeta || fields.size() != 9)
                    throw std::runtime_error("malformed execution ORDER record");
                OrderRecord rec;
                rec.orderId = parseInteger(fields[1]);
                rec.symbol = fields[2];
                rec.side = fields[3];
                rec.originalQty = parseNumber(fields[4]);
                rec.filledQty = parseNumber(fields[5]);
                rec.avgFillPrice = parseNumber(fields[6]);
                rec.status = statusFromString(fields[7]);
                rec.createdAt = fields[8];
                if (rec.orderId <= 0 || rec.symbol.empty() ||
                    (rec.side != "BUY" && rec.side != "SELL") ||
                    rec.originalQty <= 0.0 || rec.filledQty < 0.0 ||
                    rec.filledQty >= rec.originalQty || rec.avgFillPrice < 0.0 ||
                    (rec.filledQty > 0.0 && rec.avgFillPrice <= 0.0) ||
                    (rec.status != OrderStatus::NEW && rec.status != OrderStatus::PARTIALLY_FILLED) ||
                    rec.createdAt.empty() || orders.find(rec.orderId) != orders.end())
                    throw std::runtime_error("execution ORDER violates journal invariants");
                maxOrderId = std::max(maxOrderId, rec.orderId);
                orders.emplace(rec.orderId, rec);
            } else {
                throw std::runtime_error("unknown execution journal record");
            }
        }
        if (!ifs.eof() && ifs.fail())
            throw std::runtime_error("execution journal read failed");
        if (!sawMeta || nextOrderId <= maxOrderId)
            throw std::runtime_error("execution journal is incomplete or order sequence regressed");
    } catch (const std::exception& error) {
        orders.clear();
        throw std::runtime_error(std::string("invalid execution state journal: ") + error.what());
    }
}

void Execution::saveState() const {
    const std::filesystem::path target(stateFilePath);
    if (!target.parent_path().empty())
        std::filesystem::create_directories(target.parent_path());

    const std::filesystem::path temp = target.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
            throw std::runtime_error("cannot open temporary execution journal");
        out << std::setprecision(17);
        out << "META," << nextOrderId << "," << netPositionQty << "," << avgEntryPriceOpen << "\n";
        for (const auto& kv : orders) {
            const auto& o = kv.second;
            out << "ORDER,"
                << o.orderId << ","
                << o.symbol << ","
                << o.side << ","
                << o.originalQty << ","
                << o.filledQty << ","
                << o.avgFillPrice << ","
                << statusToString(o.status) << ","
                << o.createdAt << "\n";
        }
        out.flush();
        if (!out.good())
            throw std::runtime_error("execution journal write/flush failed");
    }

#ifdef _WIN32
    if (!MoveFileExW(temp.c_str(), target.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("atomic execution journal replacement failed; win32_error=" +
                                 std::to_string(GetLastError()));
#else
    std::error_code ec;
    std::filesystem::rename(temp, target, ec);
    if (ec)
        throw std::runtime_error("atomic execution journal rename failed: " + ec.message());
#endif
}
