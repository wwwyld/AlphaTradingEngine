#pragma once
#include <atomic>

class ShutdownHandler {
public:
    // Install SIGINT and SIGTERM handlers. Safe to call once at startup.
    static void install();

    // Returns true if a shutdown signal has been received.
    static bool requested();

private:
    static void handleSignal(int signal);
    static std::atomic<bool> shutdownFlag;
};
