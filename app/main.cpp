#include "core/Diagnose.h"
#include "core/Engine.h"
#include "core/RunMode.h"
#include "market/BinanceKlineClient.h"
#include "market/CandleCsvStore.h"
#include "utils/Logger.h"
#include <array>
#include <filesystem>
#include <iomanip>
#include <iostream>

int main(int argc, char** argv)
{
    std::string profile = "default";
    std::string symbol = "BTCUSDT";
    RunMode runMode = RunMode::PAPER;
    bool diagnose = false;
    bool marketSnapshot = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--diagnose") diagnose = true;
        else if (arg == "--market-snapshot") marketSnapshot = true;
        else if (arg.rfind("--symbol=", 0) == 0) symbol = arg.substr(9);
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

    if (marketSnapshot) {
        market::BinanceKlineClient client;
        const std::array<std::string, 3> intervals{{"15m", "1h", "4h"}};
        bool allOk = true;
        const std::string dataDirectory = "runtime/market_data";
        std::error_code directoryError;
        std::filesystem::create_directories(dataDirectory, directoryError);
        if (directoryError) {
            std::cerr << "[ERROR] cannot create " << dataDirectory
                      << ": " << directoryError.message() << "\n";
            return 1;
        }

        std::cout << "Public Binance USD-M Futures market snapshot\n"
                  << "Symbol: " << symbol << "\n"
                  << "Mode: read-only market data (no order endpoint)\n";

        for (const auto& interval : intervals) {
            const auto result = client.fetch(symbol, interval, 500);
            if (!result.ok) {
                allOk = false;
                std::cerr << "[ERROR] " << interval << ": " << result.error << "\n";
                continue;
            }

            const auto& latest = result.series.candles.back();
            const std::string csvPath = dataDirectory + "/" + symbol + "_" + interval + ".csv";
            std::string saveError;
            if (!market::CandleCsvStore::save(csvPath, result.series, saveError)) {
                allOk = false;
                std::cerr << "[ERROR] " << interval << " persistence: " << saveError << "\n";
                continue;
            }
            std::cout << std::fixed << std::setprecision(2)
                      << "[OK] " << interval
                      << " candles=" << result.series.candles.size()
                      << " latest_close=" << latest.close
                      << " volume=" << latest.volume
                      << " close_time_ms=" << latest.closeTimeMs
                      << " saved=" << csvPath << "\n";
        }
        return allOk ? 0 : 1;
    }

    if (diagnose) {
        FuturesAPI api("", "");
        const auto results = Diagnose::run(api, profile, runMode);
        for (const auto& r : results) {
            std::cout << (r.passed ? "[PASS] " : "[FAIL] ") << r.check << " - " << r.message << "\n";
        }
        return 0;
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
