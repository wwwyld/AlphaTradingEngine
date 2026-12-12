#include "core/Diagnose.h"
#include "core/Engine.h"
#include "core/EngineHost.h"
#include "core/ControlHttpServer.h"
#include "core/WebSocketServer.h"
#include "core/RunMode.h"
#include "utils/Logger.h"

#include <chrono>
#include <csignal>
#include <iostream>
#include <memory>
#include <thread>
#include <utility>

namespace {
volatile std::sig_atomic_t shutdownRequested = 0;
void requestShutdown(int) { shutdownRequested = 1; }
}

int main(int argc, char** argv)
{
    std::string profile = "default";
    RunMode runMode = RunMode::PAPER;
    bool diagnose = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--diagnose") diagnose = true;
        else if (arg.rfind("--profile=", 0) == 0) profile = arg.substr(10);
        else if (arg.rfind("--run-mode=", 0) == 0) {
            const auto modeText = arg.substr(11);
            const auto parsed = tryParseRunMode(modeText);
            if (!parsed.has_value()) {
                std::cerr << "invalid run mode: " << modeText
                          << " (expected: paper|shadow|live_readonly|live_trade)\n";
                return 2;
            }
            runMode = parsed.value();
        }
    }

    if (diagnose) {
        FuturesAPI api("", "");
        const auto results = Diagnose::run(api, profile, runMode);
        for (const auto& r : results) {
            std::cout << (r.passed ? "[PASS] " : "[FAIL] ") << r.check << " - " << r.message << "\n";
        }
        return 0;
    }

    auto engine = std::make_unique<Engine>(profile, runMode);
    EventBus* eventBus = &engine->eventBus;
    Logger logger;
    eventBus->subscribe([&](const Event& event) {
        logger.onEvent(event);
        std::cout << "[event] type=" << static_cast<int>(event.type)
                  << " symbol=" << event.symbol
                  << " action=" << event.action
                  << " price=" << event.price
                  << " qty=" << event.qty << "\n";
    });

    std::signal(SIGINT, requestShutdown);
    std::signal(SIGTERM, requestShutdown);

    EngineHost host(std::move(engine));
    ControlHttpServer controlServer([&host] { return host.status(); });
    WebSocketServer eventServer;
    eventBus->subscribe([&eventServer](const Event& event) {
        eventServer.publish(event);
    });

    if (!controlServer.start()) {
        std::cerr << "failed to bind read-only control API to 127.0.0.1:8080\n";
        return 1;
    }
    if (!eventServer.start()) {
        controlServer.stop();
        std::cerr << "failed to bind read-only event stream to 127.0.0.1:8081\n";
        return 1;
    }
    std::cout << "read-only control API: http://127.0.0.1:" << controlServer.port()
              << "/api/v1/system/status\n";
    std::cout << "read-only event stream: ws://127.0.0.1:" << eventServer.port()
              << "/api/v1/events\n";

    if (!host.start()) {
        eventServer.stop();
        controlServer.stop();
        std::cerr << "failed to start engine host\n";
        return 1;
    }
    host.wait();
    const auto finalStatus = host.status();
    if (finalStatus.lifecycle == EngineLifecycle::FAILED) {
        std::cerr << "engine failed: " << finalStatus.lastError << "\n";
        eventServer.stop();
        controlServer.stop();
        return 1;
    }

    std::cout << "engine replay finished; read-only APIs remain available until Ctrl+C\n";
    while (!shutdownRequested) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    eventServer.stop();
    controlServer.stop();
    return 0;
}
