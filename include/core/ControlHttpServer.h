#pragma once

#include "core/EngineStatusSnapshot.h"
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class ControlHttpServer final {
public:
    struct Config {
        std::string bindAddress = "127.0.0.1";
        std::uint16_t port = 8080;
        std::vector<std::string> allowedOrigins{
            "https://yuanlongdong.github.io",
            "http://localhost:5173"
        };
        std::size_t maxRequestBytes = 8192;
    };

    using SnapshotProvider = std::function<EngineStatusSnapshot()>;

    explicit ControlHttpServer(SnapshotProvider provider);
    ControlHttpServer(SnapshotProvider provider, Config config);
    ~ControlHttpServer();

    ControlHttpServer(const ControlHttpServer&) = delete;
    ControlHttpServer& operator=(const ControlHttpServer&) = delete;

    // This first transport is intentionally loopback-only and read-only.
    bool start();
    void stop() noexcept;
    bool running() const noexcept;
    std::uint16_t port() const noexcept;

private:
    void serve(std::intptr_t listener) noexcept;
    SnapshotProvider provider_;
    Config config_;
    mutable std::mutex mutex_;
    std::thread worker_;
    std::intptr_t listener_ = -1;
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> running_{false};
    std::uint16_t boundPort_ = 0;
    bool platformInitialized_ = false;
};
