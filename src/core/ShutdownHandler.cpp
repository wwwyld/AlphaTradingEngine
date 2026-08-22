#include "core/ShutdownHandler.h"
#include <csignal>

std::atomic<bool> ShutdownHandler::shutdownFlag{false};

void ShutdownHandler::install() {
    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);
}

bool ShutdownHandler::requested() {
    return shutdownFlag.load(std::memory_order_acquire);
}

void ShutdownHandler::handleSignal(int /*signal*/) {
    shutdownFlag.store(true, std::memory_order_release);
}
