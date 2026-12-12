#pragma once

#include "core/Event.h"
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class WebSocketServer final {
public:
    struct Config {
        std::string bindAddress = "127.0.0.1";
        std::uint16_t port = 8081;
        std::vector<std::string> allowedOrigins{
            "https://yuanlongdong.github.io",
            "http://localhost:5173"
        };
        std::size_t maxClients = 16;
        std::size_t maxFrameBytes = 8192;
        std::size_t maxPendingEvents = 256;
        std::size_t maxClientQueue = 64;
    };

    WebSocketServer();
    explicit WebSocketServer(Config config);
    ~WebSocketServer();

    WebSocketServer(const WebSocketServer&) = delete;
    WebSocketServer& operator=(const WebSocketServer&) = delete;

    bool start();
    void stop() noexcept;
    bool publish(const Event& event) noexcept;
    bool running() const noexcept;
    std::uint16_t port() const noexcept;
    std::uint64_t droppedEvents() const noexcept;

private:
    struct Client;
    void acceptLoop(std::intptr_t listener) noexcept;
    void broadcastLoop() noexcept;
    void clientLoop(const std::shared_ptr<Client>& client) noexcept;

    Config config_;
    mutable std::mutex mutex_;
    std::condition_variable queueChanged_;
    std::deque<std::string> pendingEvents_;
    std::vector<std::shared_ptr<Client>> clients_;
    std::thread acceptThread_;
    std::thread broadcastThread_;
    std::intptr_t listener_ = -1;
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> running_{false};
    std::atomic<std::uint64_t> droppedEvents_{0};
    std::uint16_t boundPort_ = 0;
    bool platformInitialized_ = false;
};
