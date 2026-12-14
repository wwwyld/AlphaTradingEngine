#include "core/Diagnose.h"
#include "core/Engine.h"
#include "core/RunMode.h"
#include "utils/Logger.h"
#include <iostream>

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
        bool allPassed = true;
        for (const auto& r : results) {
            std::cout << (r.passed ? "[PASS] " : "[FAIL] ") << r.check << " - " << r.message << "\n";
            allPassed = allPassed && r.passed;
        }
        return allPassed ? 0 : 1;
    }

    Engine engine(profile, runMode);
    Logger logger;

    engine.eventBus.subscribe([&](const Event& e) {
        logger.onEvent(e);
        std::cout << "[event] type=" << static_cast<int>(e.type)
                  << " symbol=" << e.symbol
                  << " action=" << e.action
                  << " price=" << e.price
                  << " qty=" << e.qty << "\n";
    });

    engine.run();

    return 0;
}
