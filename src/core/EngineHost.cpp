#include "core/EngineHost.h"

#include <exception>
#include <stdexcept>
#include <utility>

EngineHost::EngineHost(std::unique_ptr<Engine> engine)
    : engine_(std::move(engine)) {
    if (!engine_) {
        throw std::invalid_argument("EngineHost requires a non-null Engine");
    }
}

EngineHost::~EngineHost() {
    wait();
}

bool EngineHost::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (started_) {
        return false;
    }
    started_ = true;
    worker_ = std::thread([this] {
        try {
            engine_->run();
        } catch (const std::exception& error) {
            std::lock_guard<std::mutex> workerLock(mutex_);
            workerError_ = error.what();
        } catch (...) {
            std::lock_guard<std::mutex> workerLock(mutex_);
            workerError_ = "unknown engine worker exception";
        }
        std::lock_guard<std::mutex> workerLock(mutex_);
        finished_ = true;
    });
    return true;
}

void EngineHost::wait() {
    if (worker_.joinable()) {
        worker_.join();
    }
}

EngineStatusSnapshot EngineHost::status() const {
    EngineStatusSnapshot snapshot = engine_->status();
    std::lock_guard<std::mutex> lock(mutex_);
    if (!workerError_.empty()) {
        snapshot.lifecycle = EngineLifecycle::FAILED;
        snapshot.lastError = workerError_;
    }
    return snapshot;
}

bool EngineHost::started() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return started_;
}
