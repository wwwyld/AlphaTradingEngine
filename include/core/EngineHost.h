#pragma once

#include "core/Engine.h"
#include "core/EngineStatusSnapshot.h"
#include <memory>
#include <mutex>
#include <thread>
#include <string>

class EngineHost final {
public:
    explicit EngineHost(std::unique_ptr<Engine> engine);
    ~EngineHost();

    EngineHost(const EngineHost&) = delete;
    EngineHost& operator=(const EngineHost&) = delete;

    // Starts the single owned Engine on a worker thread. A host can be started once.
    bool start();
    // Waits for the finite/replay engine run to finish. This does not cancel a running source.
    void wait();

    EngineStatusSnapshot status() const;
    bool started() const noexcept;

private:
    std::unique_ptr<Engine> engine_;
    mutable std::mutex mutex_;
    std::thread worker_;
    bool started_ = false;
    bool finished_ = false;
    std::string workerError_;
};
