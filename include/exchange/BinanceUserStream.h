#pragma once
#include "core/Execution.h"
#include "core/ReplayGuard.h"
#include "exchange/WebSocketConnector.h"
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class BinanceUserStream {
public:
    BinanceUserStream(Execution& execution,
                      ReplayGuard replayGuard = ReplayGuard("runtime/replay_guard.log"),
                      std::function<bool(const std::string&)> keepAliveFn = {},
                      std::function<std::string()> renewListenKeyFn = {},
                      std::unique_ptr<IWebSocketConnector> connector = makeDefaultWebSocketConnector(),
                      std::size_t maxBufferSize = 1024,
                      std::string bufferFilePath = "runtime/replay_buffer.csv");

    void attachListenKey(const std::string& listenKey, std::int64_t nowEpochSec);
    std::vector<Event> maintain(std::int64_t nowEpochSec, const std::string& timestamp);

    // Parse and apply a websocket ORDER_TRADE_UPDATE message payload.
    std::vector<Event> onMessage(const std::string& rawMessage,
                                 const std::string& timestamp,
                                 std::int64_t nowEpochSec = 0);

private:
    struct BufferedMessage {
        std::int64_t seq = 0;
        std::string raw;
        std::string timestamp;
        std::int64_t nowEpochSec = 0;
    };

    static OrderStatus mapStatus(const std::string& status);
    static std::int64_t extractSequence(const std::string& rawMessage);

    std::vector<Event> processMessage(const std::string& rawMessage,
                                      const std::string& timestamp,
                                      std::int64_t nowEpochSec);
    std::vector<Event> flushBuffered();
    void loadBufferedFromDisk();
    void saveBufferedToDisk() const;

    Execution& execution;
    ReplayGuard replayGuard;
    std::function<bool(const std::string&)> keepAliveFn;
    std::function<std::string()> renewListenKeyFn;
    std::unique_ptr<IWebSocketConnector> connector;

    std::string listenKey;
    std::string wsUrl;
    std::int64_t lastKeepAliveSec = 0;
    std::int64_t lastMessageSec = 0;
    std::int64_t nextReconnectSec = 0;
    std::int64_t reconnectBackoffSec = 5;
    bool connected = false;
    bool switching = false;
    std::deque<BufferedMessage> buffered;
    std::size_t maxBufferSize;
    std::string bufferFilePath;
};
