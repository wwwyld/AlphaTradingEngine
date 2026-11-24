#include "core/Diagnose.h"
#include "core/Engine.h"
#include "core/RunMode.h"
#include "market/BinanceKlineClient.h"
#include "market/CandleCsvStore.h"
#include "market/BinanceFundingRateClient.h"
#include "market/FundingRateCsvStore.h"
#include "research/PortfolioBacktestEngine.h"
#include "research/TrendPullbackBreakoutStrategy.h"
#include "research/WalkForwardTrainer.h"
#include "utils/Logger.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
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
    bool downloadHistory = false;
    bool runBacktest = false;
    bool runWalkForward = false;
    std::int64_t historyDays = 365;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--diagnose") diagnose = true;
        else if (arg == "--market-snapshot") marketSnapshot = true;
        else if (arg == "--download-history") downloadHistory = true;
        else if (arg == "--backtest") runBacktest = true;
        else if (arg == "--walk-forward") runWalkForward = true;
        else if (arg.rfind("--history-days=", 0) == 0) {
            try { historyDays = std::stoll(arg.substr(15)); }
            catch (...) { std::cerr << "invalid --history-days value\n"; return 2; }
            if (historyDays < 1 || historyDays > 3650) {
                std::cerr << "--history-days must be between 1 and 3650\n";
                return 2;
            }
        }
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


    if (downloadHistory) {
        market::BinanceKlineClient client;
        const std::array<std::string, 3> intervals{{"15m", "1h", "4h"}};
        const auto now = std::chrono::system_clock::now().time_since_epoch();
        const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
        const std::int64_t endTimeMs = nowMs;
        const std::int64_t startTimeMs = endTimeMs - historyDays * 24LL * 60LL * 60LL * 1000LL;
        const std::string dataDirectory = "runtime/market_data";
        std::error_code directoryError;
        std::filesystem::create_directories(dataDirectory, directoryError);
        if (directoryError) {
            std::cerr << "[ERROR] cannot create " << dataDirectory
                      << ": " << directoryError.message() << "\n";
            return 1;
        }

        std::cout << "Binance USD-M Futures historical data download\n"
                  << "Symbol: " << symbol << "\n"
                  << "Requested days: " << historyDays << "\n"
                  << "Only fully closed candles will be persisted.\n";

        bool allOk = true;
        for (const auto& interval : intervals) {
            auto result = client.fetchHistorical(symbol, interval, startTimeMs, endTimeMs);
            if (!result.ok) {
                allOk = false;
                std::cerr << "[ERROR] " << interval << ": " << result.error << "\n";
                continue;
            }

            auto& candles = result.series.candles;
            candles.erase(std::remove_if(candles.begin(), candles.end(),
                [nowMs](const market::Candle& candle) { return candle.closeTimeMs >= nowMs; }),
                candles.end());
            if (candles.empty()) {
                allOk = false;
                std::cerr << "[ERROR] " << interval << ": no fully closed candles in range\n";
                continue;
            }
            if (!result.series.hasContinuousTimestamps()) {
                allOk = false;
                std::cerr << "[ERROR] " << interval << ": timestamp gaps detected; refusing to save incomplete history\n";
                continue;
            }

            const std::string csvPath = dataDirectory + "/" + symbol + "_" + interval + "_history.csv";
            std::string saveError;
            if (!market::CandleCsvStore::save(csvPath, result.series, saveError)) {
                allOk = false;
                std::cerr << "[ERROR] " << interval << " persistence: " << saveError << "\n";
                continue;
            }
            std::cout << "[OK] " << interval
                      << " candles=" << candles.size()
                      << " first_open_ms=" << candles.front().openTimeMs
                      << " last_close_ms=" << candles.back().closeTimeMs
                      << " saved=" << csvPath << "\n";
        }
        market::BinanceFundingRateClient fundingClient;
        const auto funding = fundingClient.fetchHistorical(symbol, startTimeMs, endTimeMs);
        if (!funding.ok) {
            allOk = false;
            std::cerr << "[ERROR] funding rates: " << funding.error << "\n";
        } else {
            const std::string fundingPath = dataDirectory + "/" + symbol + "_funding_history.csv";
            std::string fundingSaveError;
            if (!market::FundingRateCsvStore::save(fundingPath, funding.series, fundingSaveError)) {
                allOk = false;
                std::cerr << "[ERROR] funding persistence: " << fundingSaveError << "\n";
            } else {
                std::cout << "[OK] funding_rates=" << funding.series.rates.size()
                          << " first_time_ms=" << funding.series.rates.front().fundingTimeMs
                          << " last_time_ms=" << funding.series.rates.back().fundingTimeMs
                          << " saved=" << fundingPath << "\n";
            }
        }
        return allOk ? 0 : 1;
    }

    if (runWalkForward) {
        const std::string dataDirectory = "runtime/market_data/";
        market::KlineSeries m15, h1, h4;
        market::FundingRateSeries funding;
        std::string error;
        if (!market::CandleCsvStore::load(dataDirectory + symbol + "_15m_history.csv", symbol, "15m", m15, error) ||
            !market::CandleCsvStore::load(dataDirectory + symbol + "_1h_history.csv", symbol, "1h", h1, error) ||
            !market::CandleCsvStore::load(dataDirectory + symbol + "_4h_history.csv", symbol, "4h", h4, error) ||
            !market::FundingRateCsvStore::load(dataDirectory + symbol + "_funding_history.csv", symbol, funding, error)) {
            std::cerr << "[ERROR] cannot load historical data: " << error << "\n";
            return 1;
        }
        if (!m15.hasContinuousTimestamps() || !h1.hasContinuousTimestamps() || !h4.hasContinuousTimestamps()) {
            std::cerr << "[ERROR] historical candles contain timestamp gaps\n";
            return 1;
        }
        research::WalkForwardTrainerConfig trainerConfig;
        trainerConfig.trainBars = 180 * 96;
        trainerConfig.testBars = 30 * 96;
        trainerConfig.stepBars = 30 * 96;
        trainerConfig.minimumTrainTrades = 8;
        research::PortfolioBacktestConfig backtestConfig;
        backtestConfig.initialBalance = 100.0;
        backtestConfig.riskFraction = 0.01;
        backtestConfig.maxLeverage = 1.0;
        backtestConfig.takerFeeRate = 0.0005;
        backtestConfig.slippageBps = 2.0;
        const auto result = research::WalkForwardTrainer(trainerConfig).run(m15, h1, h4, funding, backtestConfig);
        if (!result.valid) {
            std::cerr << "[ERROR] walk-forward training failed: " << result.error << "\n";
            return 1;
        }
        std::cout << std::fixed << std::setprecision(4)
                  << "BTCUSDT rolling walk-forward (out-of-sample only)\n"
                  << "Train: 180 days | Test: 30 days | Step: 30 days\n";
        for (std::size_t i = 0; i < result.folds.size(); ++i) {
            const auto& fold = result.folds[i];
            std::cout << "Fold " << (i + 1)
                      << " | breakout=" << fold.selected.breakoutLookback
                      << " ATR-stop=" << fold.selected.atrStopMultiplier
                      << " RR=" << fold.selected.rewardRisk
                      << " | train PF=" << fold.train.profitFactor
                      << " train DD=" << fold.train.maxDrawdown * 100.0 << "%"
                      << " | OOS return=" << fold.test.totalReturn * 100.0 << "%"
                      << " OOS trades=" << fold.test.trades
                      << " OOS PF=" << fold.test.profitFactor
                      << " OOS DD=" << fold.test.maxDrawdown * 100.0 << "%\n";
        }
        std::cout << "Initial OOS equity: " << result.initialBalance << " USDT\n"
                  << "Final compounded OOS equity: " << result.finalBalance << " USDT\n"
                  << "Compounded OOS return: " << (result.finalBalance / result.initialBalance - 1.0) * 100.0 << "%\n"
                  << "OOS trades: " << result.outOfSampleTrades
                  << " | Worst fold OOS drawdown: " << result.maxOutOfSampleDrawdown * 100.0 << "%\n"
                  << "Training score: log(PF)*0.5 + return*0.25 - drawdown*1.5; candidates with fewer than 8 trades, PF<=1 or non-positive return are rejected.\n";
        return 0;
    }

    if (runBacktest) {
        const std::string dataDirectory = "runtime/market_data/";
        market::KlineSeries m15, h1, h4;
        market::FundingRateSeries funding;
        std::string error;
        if (!market::CandleCsvStore::load(dataDirectory + symbol + "_15m_history.csv", symbol, "15m", m15, error) ||
            !market::CandleCsvStore::load(dataDirectory + symbol + "_1h_history.csv", symbol, "1h", h1, error) ||
            !market::CandleCsvStore::load(dataDirectory + symbol + "_4h_history.csv", symbol, "4h", h4, error) ||
            !market::FundingRateCsvStore::load(dataDirectory + symbol + "_funding_history.csv", symbol, funding, error)) {
            std::cerr << "[ERROR] cannot load historical data: " << error << "\n";
            return 1;
        }
        if (!m15.hasContinuousTimestamps() || !h1.hasContinuousTimestamps() ||
            !h4.hasContinuousTimestamps()) {
            std::cerr << "[ERROR] historical candles contain timestamp gaps\n";
            return 1;
        }
        research::TrendPullbackBreakoutStrategy strategy;
        const auto signals = strategy.generate(m15, h1, h4);
        research::PortfolioBacktestConfig config;
        config.initialBalance = 100.0;
        config.riskFraction = 0.01;
        config.maxLeverage = 1.0;
        config.takerFeeRate = 0.0005;
        config.slippageBps = 2.0;
        const auto result = research::PortfolioBacktestEngine(config).run(m15, funding, signals);
        if (!result.valid) {
            std::cerr << "[ERROR] backtest failed: " << result.error << "\n";
            return 1;
        }
        std::cout << std::fixed << std::setprecision(4)
                  << "BTCUSDT trend-pullback-breakout backtest (paper / historical only)\n"
                  << "Initial balance: " << result.initialBalance << " USDT\n"
                  << "Final balance: " << result.finalBalance << " USDT\n"
                  << "Net PnL: " << result.netProfit << " USDT\n"
                  << "Return: " << result.totalReturn * 100.0 << "%\n"
                  << "Trades: " << result.trades << " | Win rate: " << result.winRate * 100.0 << "%\n"
                  << "Profit factor: " << result.profitFactor << " | Payoff ratio: " << result.payoffRatio << "\n"
                  << "Max drawdown (mark-to-market): " << result.maxDrawdown * 100.0 << "%\n"
                  << "Fees: " << result.totalFees << " USDT | Funding cash flow: " << result.totalFunding << " USDT\n"
                  << "Assumptions: risk 1%, leverage cap 1x, taker fee 5 bps/side, slippage 2 bps/side\n";
        return 0;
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
