#include "core/Diagnose.h"
#include "core/Engine.h"
#include "core/RunMode.h"
#include "core/BinanceMarkPriceSource.h"
#include "core/BinanceMultiTimeframeMarketDataSource.h"
#include "utils/Logger.h"
#include <iostream>
#include <memory>
int main(int argc, char** argv) {
    std::string profile = "default";
    std::string marketSource = "csv";
    RunMode runMode = RunMode::PAPER;
    bool diagnose = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--diagnose") diagnose = true;
        else if (arg.rfind("--profile=", 0) == 0) profile = arg.substr(10);
        else if (arg.rfind("--market-source=", 0) == 0) marketSource = arg.substr(16);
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
    if (marketSource != "csv" && marketSource != "binance-rest" && marketSource != "binance-mtf") {
        std::cerr << "invalid market source (expected: csv|binance-rest|binance-mtf)\n"; return 2;
    }
    if ((marketSource == "binance-rest" || marketSource == "binance-mtf") && runMode != RunMode::SHADOW) {
        std::cerr << "binance-rest is currently shadow-only; PAPER is blocked until the BTCUSDT multi-timeframe strategy and risk sizing are integrated\n";
        return 2;
    }
    if (diagnose) {
        FuturesAPI api("", "");
        const auto results = Diagnose::run(api, profile, runMode);
        for (const auto& r : results)
            std::cout << (r.passed ? "[PASS] " : "[FAIL] ") << r.check << " - " << r.message << "\n";
        return 0;
    }
    std::unique_ptr<IMarketDataSource> source;
    if (marketSource == "binance-rest") {
        source = std::make_unique<BinanceMarkPriceSource>("BTCUSDT");
        std::cout << "Starting Binance BTCUSDT mark-price polling in SHADOW mode; no orders will be submitted.\n";
    } else if (marketSource == "binance-mtf") {
        source = std::make_unique<BinanceMultiTimeframeMarketDataSource>("BTCUSDT");
        std::cout << "Starting Binance BTCUSDT 15m/1h/4h closed-candle feed in SHADOW mode; no orders will be submitted.\n";
    }
    Engine engine(profile, runMode, std::move(source));
    Logger logger;
    engine.eventBus.subscribe([&](const Event& e) {
        logger.onEvent(e);
        std::cout << "[event] type=" << static_cast<int>(e.type) << " symbol=" << e.symbol
                  << " action=" << e.action << " price=" << e.price << " qty=" << e.qty << "\n";
    });
    engine.run();
    return 0;
}
