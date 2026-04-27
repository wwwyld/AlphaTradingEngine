#include "exchange/BinanceUserStream.h"
#include "utils/SimpleJson.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

BinanceUserStream::BinanceUserStream(Execution& execution,
                                     ReplayGuard replayGuard,
                                     std::function<bool(const std::string&)> keepAliveFn,
                                     std::function<std::string()> renewListenKeyFn,
                                     std::unique_ptr<IWebSocketConnector> connector,
                                     std::size_t maxBufferSize,
                                     std::string bufferFilePath)
    : execution(execution),
      replayGuard(std::move(replayGuard)),
      keepAliveFn(std::move(keepAliveFn)),
      renewListenKeyFn(std::move(renewListenKeyFn)),
      connector(std::move(connector)),
      maxBufferSize(maxBufferSize),
      bufferFilePath(std::move(bufferFilePath)) {
    loadBufferedFromDisk();
}

void BinanceUserStream::loadBufferedFromDisk() {
    buffered.clear();
    std::ifstream ifs(bufferFilePath);
    if (!ifs.is_open()) return;

    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty()) continue;

        std::stringstream ss(line);
        std::string seq, now, ts, raw;
        std::getline(ss, seq, ',');
        std::getline(ss, now, ',');
        std::getline(ss, ts, ',');
        std::getline(ss, raw);
        if (seq.empty() || now.empty()) continue;

        buffered.push_back(BufferedMessage{std::stoll(seq), raw, ts, std::stoll(now)});
    }
}

void BinanceUserStream::saveBufferedToDisk() const {
    const std::filesystem::path p(bufferFilePath);
    if (!p.parent_path().empty()) {
        std::filesystem::create_directories(p.parent_path());
    }

    std::ofstream ofs(bufferFilePath, std::ios::trunc);
    if (!ofs.is_open()) return;

    for (const auto& m : buffered) {
        ofs << m.seq << "," << m.nowEpochSec << "," << m.timestamp << "," << m.raw << "\n";
    }
}

void BinanceUserStream::attachListenKey(const std::string& key, std::int64_t nowEpochSec) {
    listenKey = key;
    wsUrl = "wss://fstream.binance.com/ws/" + listenKey;

    lastKeepAliveSec = nowEpochSec;
    lastMessageSec = nowEpochSec;
    nextReconnectSec = nowEpochSec;
    reconnectBackoffSec = 5;
    switching = false;

    connected = connector && connector->connect(wsUrl);
}

OrderStatus BinanceUserStream::mapStatus(const std::string& status) {
    if (status == "FILLED") return OrderStatus::FILLED;
    if (status == "PARTIALLY_FILLED") return OrderStatus::PARTIALLY_FILLED;
    if (status == "CANCELED") return OrderStatus::CANCELED;
    if (status == "REJECTED") return OrderStatus::REJECTED;
    return OrderStatus::NEW;
}

std::int64_t BinanceUserStream::extractSequence(const std::string& rawMessage) {
    if (auto e = SimpleJson::extractInt64(rawMessage, "E"); e.has_value()) return e.value();
    if (auto t = SimpleJson::extractInt64(rawMessage, "T"); t.has_value()) return t.value();
    if (auto t2 = SimpleJson::extractInt64(rawMessage, "t"); t2.has_value()) return t2.value();
    if (auto i = SimpleJson::extractInt64(rawMessage, "i"); i.has_value()) return i.value();
    return 0;
}

std::vector<Event> BinanceUserStream::processMessage(const std::string& rawMessage,
                                                     const std::string& timestamp,
                                                     std::int64_t nowEpochSec) {
    std::vector<Event> out;

    const auto eventType = SimpleJson::extractString(rawMessage, "e").value_or("");
    if (eventType != "ORDER_TRADE_UPDATE") {
        return out;
    }

    if (nowEpochSec > 0) {
        lastMessageSec = nowEpochSec;
        connected = true;
    }

    const auto orderId = SimpleJson::extractInt64(rawMessage, "i").value_or(0);
    const auto tradeId = SimpleJson::extractInt64(rawMessage, "t").value_or(-1);
    const auto cumQtyStr = SimpleJson::extractString(rawMessage, "z").value_or("0");
    const auto symbol = SimpleJson::extractString(rawMessage, "s").value_or("");
    const auto side = SimpleJson::extractString(rawMessage, "S").value_or("");
    const auto status = SimpleJson::extractString(rawMessage, "X").value_or("NEW");
    const auto avgPriceStr = SimpleJson::extractString(rawMessage, "ap").value_or("0");

    const std::string dedupeKey = symbol + "|" + std::to_string(orderId) + "|" +
                                  std::to_string(tradeId) + "|" + cumQtyStr + "|" + status;
    if (!replayGuard.shouldProcess(dedupeKey)) {
        Event e;
        e.type = EventType::RISK;
        e.symbol = symbol;
        e.action = "replay_duplicate_skipped|id=" + std::to_string(orderId);
        e.timestamp = timestamp;
        out.push_back(e);
        return out;
    }

    ExchangeOrderReport report;
    report.orderId = orderId;
    report.symbol = symbol;
    report.side = side;
    report.status = mapStatus(status);
    report.filledQty = std::stod(cumQtyStr);
    report.avgFillPrice = std::stod(avgPriceStr);

    auto reconcileEvents = execution.reconcileWithExchangeReports({report}, timestamp);
    out.insert(out.end(), reconcileEvents.begin(), reconcileEvents.end());
    return out;
}

std::vector<Event> BinanceUserStream::flushBuffered() {
    std::vector<BufferedMessage> msgs(buffered.begin(), buffered.end());
    buffered.clear();
    saveBufferedToDisk();

    std::stable_sort(msgs.begin(), msgs.end(), [](const auto& a, const auto& b) {
        return a.seq < b.seq;
    });

    std::vector<Event> out;
    for (const auto& m : msgs) {
        auto events = processMessage(m.raw, m.timestamp, m.nowEpochSec);
        out.insert(out.end(), events.begin(), events.end());
    }
    return out;
}

std::vector<Event> BinanceUserStream::maintain(std::int64_t nowEpochSec, const std::string& timestamp) {
    std::vector<Event> out;
    if (listenKey.empty()) return out;

    if (connector && connector->isConnected()) {
        std::string raw;
        if (connector->pollText(raw)) {
            auto events = onMessage(raw, timestamp, nowEpochSec);
            out.insert(out.end(), events.begin(), events.end());
        }
    }

    if (connected && nowEpochSec - lastMessageSec >= 65) {
        connected = false;
        switching = true;
        if (connector) connector->disconnect();

        nextReconnectSec = nowEpochSec + reconnectBackoffSec;
        reconnectBackoffSec = std::min<std::int64_t>(reconnectBackoffSec * 2, 300);

        Event e;
        e.type = EventType::RISK;
        e.action = "ws_stale_reconnect_scheduled";
        e.timestamp = timestamp;
        out.push_back(e);
    }

    if (!connected && nowEpochSec >= nextReconnectSec) {
        bool ok = connector && connector->connect(wsUrl);
        Event e;
        e.type = EventType::RISK;
        e.action = ok ? "ws_resubscribed" : "ws_reconnect_failed";
        e.timestamp = timestamp;
        out.push_back(e);

        if (ok) {
            connected = true;
            switching = false;
            lastMessageSec = nowEpochSec;
            reconnectBackoffSec = 5;
            auto replayed = flushBuffered();
            out.insert(out.end(), replayed.begin(), replayed.end());
        } else {
            nextReconnectSec = nowEpochSec + reconnectBackoffSec;
            reconnectBackoffSec = std::min<std::int64_t>(reconnectBackoffSec * 2, 300);
        }
    }

    if (nowEpochSec - lastKeepAliveSec >= 30 * 60) {
        bool ok = true;
        if (keepAliveFn) {
            ok = keepAliveFn(listenKey);
        }

        Event e;
        e.type = EventType::RISK;
        e.action = ok ? "listenKey_keepalive_ok" : "listenKey_keepalive_failed";
        e.timestamp = timestamp;
        out.push_back(e);

        if (!ok) {
            switching = true;
            std::string newListenKey;
            if (renewListenKeyFn) {
                newListenKey = renewListenKeyFn();
            }

            if (!newListenKey.empty() && newListenKey != listenKey) {
                listenKey = newListenKey;
                wsUrl = "wss://fstream.binance.com/ws/" + listenKey;

                if (connector) connector->disconnect();
                connected = connector && connector->connect(wsUrl);

                Event switchEvent;
                switchEvent.type = EventType::RISK;
                switchEvent.action = connected ? "listenKey_rotated_resubscribed"
                                               : "listenKey_rotated_reconnect_failed";
                switchEvent.timestamp = timestamp;
                out.push_back(switchEvent);

                if (connected) {
                    switching = false;
                    lastMessageSec = nowEpochSec;
                    reconnectBackoffSec = 5;
                    auto replayed = flushBuffered();
                    out.insert(out.end(), replayed.begin(), replayed.end());
                } else {
                    nextReconnectSec = nowEpochSec + reconnectBackoffSec;
                    reconnectBackoffSec = std::min<std::int64_t>(reconnectBackoffSec * 2, 300);
                }
            } else {
                connected = false;
                if (connector) connector->disconnect();
                nextReconnectSec = nowEpochSec + reconnectBackoffSec;
                reconnectBackoffSec = std::min<std::int64_t>(reconnectBackoffSec * 2, 300);
            }
        }

        lastKeepAliveSec = nowEpochSec;
    }

    return out;
}

std::vector<Event> BinanceUserStream::onMessage(const std::string& rawMessage,
                                                const std::string& timestamp,
                                                std::int64_t nowEpochSec) {
    std::vector<Event> out;

    if (switching || !connected) {
        if (buffered.size() >= maxBufferSize) {
            buffered.pop_front();
            Event warn;
            warn.type = EventType::RISK;
            warn.action = "buffer_capacity_warning_dropped_oldest";
            warn.timestamp = timestamp;
            out.push_back(warn);
        }
        buffered.push_back(BufferedMessage{extractSequence(rawMessage), rawMessage, timestamp, nowEpochSec});
        saveBufferedToDisk();

        Event e;
        e.type = EventType::RISK;
        e.action = "message_buffered_during_switch";
        e.timestamp = timestamp;
        out.push_back(e);
        return out;
    }

    return processMessage(rawMessage, timestamp, nowEpochSec);
}
