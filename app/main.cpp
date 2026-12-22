#include "core/Diagnose.h"
#include "core/Engine.h"
#include "core/RunMode.h"
#include "exchange/HistoricalKlineDownloader.h"
#include "exchange/KlineCsvCache.h"
#include "research/RegimeStrategyBacktest.h"
#include "research/OfflineBtcusdtBacktestRunner.h"
#include "research/CalendarBacktestRunner.h"
#include "research/ShortOnlyBacktestRunner.h"
#include "research/FullPeriodShortBreakoutBacktestRunner.h"
#include "research/FreqtradeStrategy001BacktestRunner.h"
#include "utils/Logger.h"
#include "utils/SimpleJson.h"

#include <algorithm>
#include <cstdint>
#include <climits>
#include <filesystem>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

bool parseInt64Arg(const std::string& text, std::int64_t& value) {
    try {
        std::size_t used = 0;
        const auto parsed = std::stoll(text, &used);
        if (used != text.size() || parsed < 0) return false;
        value = parsed;
        return true;
    } catch (...) { return false; }
}

int runHistoricalBacktest(std::int64_t startTimeMs, std::int64_t requestedEndTimeMs,
                          const std::string& cacheDirectory) {
    FuturesAPI api("", "");
    const auto serverTimeRaw = api.getServerTime();
    const auto serverTime = SimpleJson::extractInt64(serverTimeRaw, "serverTime");
    if (!serverTime || *serverTime <= 0) {
        std::cerr << "[FAIL] cannot obtain Binance futures server time\n";
        return 2;
    }
    const std::int64_t exchangeServerTime = static_cast<std::int64_t>(*serverTime);
    const std::int64_t cutoff = requestedEndTimeMs > 0
        ? std::min(exchangeServerTime, requestedEndTimeMs) : exchangeServerTime;
    if (cutoff <= startTimeMs) {
        std::cerr << "[FAIL] end time must be later than start time\n";
        return 2;
    }

    std::error_code fsError;
    std::filesystem::create_directories(cacheDirectory, fsError);
    if (fsError) {
        std::cerr << "[FAIL] cannot create cache directory: " << fsError.message() << "\n";
        return 2;
    }

    exchange::HistoricalKlineDownloader downloader(api);
    const auto cachePath = [&](const std::string& interval) {
        return (std::filesystem::path(cacheDirectory) /
            ("BTCUSDT_" + interval + "_" + std::to_string(startTimeMs) +
             "_" + std::to_string(cutoff) + ".csv")).string();
    };
    const auto loadOrDownload = [&](const std::string& interval) {
        exchange::HistoricalKlineDownloadResult result;
        result.series.symbol = "BTCUSDT";
        result.series.interval = interval;
        market::KlineSeries cached;
        const auto path = cachePath(interval);
        const std::int64_t duration = exchange::klineIntervalDurationMs(interval);
        const std::int64_t expectedLastOpen = duration > 0 && cutoff >= duration
            ? ((cutoff - duration) / duration) * duration : -1;
        if (std::filesystem::exists(path) &&
            exchange::KlineCsvCache::load(path, cached) &&
            cached.symbol == "BTCUSDT" && cached.interval == interval &&
            !cached.candles.empty() && expectedLastOpen >= 0 &&
            cached.candles.front().openTimeMs >= startTimeMs &&
            cached.candles.back().openTimeMs == expectedLastOpen &&
            cached.candles.back().closeTimeMs < cutoff) {
            result.valid = true;
            result.series = std::move(cached);
            return result;
        }
        result = downloader.downloadClosed("BTCUSDT", interval, startTimeMs, cutoff);
        if (result.valid) {
            std::string error;
            if (!exchange::KlineCsvCache::save(path, result.series, &error)) {
                result.valid = false;
                result.error = "cache_write_failed: " + error;
            }
        }
        return result;
    };

    const auto m15 = loadOrDownload("15m");
    const auto h1 = loadOrDownload("1h");
    const auto h4 = loadOrDownload("4h");
    for (const auto* item : {&m15, &h1, &h4}) {
        if (!item->valid) {
            std::cerr << "[FAIL] historical " << item->series.interval
                      << " data: " << item->error << "\\n";
            return 3;
        }
    }

    // Default classifier needs at least long EMA + ATR warm-up on both
    // higher timeframes. Do not silently run a mostly-Unknown backtest.
    constexpr std::size_t minimumContextBars = 216;
    if (h1.series.candles.size() < minimumContextBars ||
        h4.series.candles.size() < minimumContextBars) {
        std::cerr << "[FAIL] insufficient higher-timeframe warm-up; need at least "
                  << minimumContextBars << " closed candles on both 1h and 4h. "
                  << "Extend --start-ms further into the past.\\n";
        return 4;
    }

    std::vector<research::FundingEvent> funding;
    std::int64_t fundingCursor = startTimeMs;
    for (std::size_t page = 0; page < 100; ++page) {
        const auto raw = api.getFundingRateHistoryRaw("BTCUSDT", fundingCursor, cutoff, 1000);
        if (raw.empty()) {
            std::cerr << "[FAIL] empty Binance funding history response\n";
            return 6;
        }
        const auto events = FuturesAPI::parseFundingRateHistory(raw, "BTCUSDT");
        if (events.empty()) {
            if (funding.empty()) {
                std::cerr << "[FAIL] no valid BTCUSDT funding events parsed\n";
                return 6;
            }
            break;
        }
        for (const auto& event : events) {
            if (event.fundingTimeMs < fundingCursor || event.fundingTimeMs > cutoff) continue;
            funding.push_back({event.fundingTimeMs, event.markPrice, event.fundingRate});
        }
        if (events.size() < 1000) break;
        const auto lastTime = events.back().fundingTimeMs;
        if (lastTime < fundingCursor || lastTime == INT64_MAX) {
            std::cerr << "[FAIL] funding pagination did not advance\n";
            return 6;
        }
        fundingCursor = lastTime + 1;
        if (page == 99) {
            std::cerr << "[FAIL] funding history exceeded pagination safety limit\n";
            return 6;
        }
    }
    std::sort(funding.begin(), funding.end(), [](const auto& a, const auto& b) {
        return a.timestampMs < b.timestampMs;
    });
    funding.erase(std::unique(funding.begin(), funding.end(), [](const auto& a, const auto& b) {
        return a.timestampMs == b.timestampMs;
    }), funding.end());

    const auto result = research::RegimeStrategyBacktest{}.run(
        m15.series, h1.series, h4.series, funding);
    if (!result.valid) {
        std::cerr << "[FAIL] regime strategy backtest rejected data: "
                  << result.error << "\n";
        return 7;
    }

    const auto& stats = result.portfolio;
    std::cout << "=== BTCUSDT PAPER HISTORICAL BACKTEST ===\n"
              << "cutoff_server_time_ms: " << cutoff << "\n"
              << "bars_15m: " << m15.series.candles.size() << "\n"
              << "bars_1h: " << h1.series.candles.size() << "\n"
              << "bars_4h: " << h4.series.candles.size() << "\n"
              << "funding_events: " << funding.size() << "\n"
              << "regime_uptrend_bars: " << result.uptrendBars << "\n"
              << "regime_downtrend_bars: " << result.downtrendBars << "\n"
              << "regime_range_bars: " << result.rangeBars << "\n"
              << "regime_unknown_bars: " << result.unknownBars << "\n"
              << "initial_equity_usdt: " << stats.initialEquity << "\n"
              << "final_equity_usdt: " << stats.finalEquity << "\n"
              << "net_return_pct: " << stats.totalReturn * 100.0 << "\n"
              << "max_drawdown_pct: " << stats.maxDrawdown * 100.0 << "\n"
              << "trades: " << stats.trades << "\n"
              << "win_rate_pct: " << stats.winRate * 100.0 << "\n"
              << "gross_pnl_usdt: " << stats.grossPnl << "\n"
              << "fees_usdt: " << stats.totalFees << "\n"
              << "funding_usdt: " << stats.totalFunding << "\n"
              << "cache_directory: " << cacheDirectory << "\n"
              << "NOTE: gross RR target is not net RR; no profitability claim.\n";
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    std::string profile = "default";
    std::string cacheDirectory = "data/historical/binance_um/BTCUSDT";
    RunMode runMode = RunMode::PAPER;
    bool diagnose = false;
    bool historicalBacktest = false;
    bool sharedTournamentOnly = false;
    bool calendarBacktest = false;
    bool shortOnlyBacktest = false;
    bool fullPeriodShortBreakoutBacktest = false;
    bool freqtradeStrategy001Backtest = false;
    bool freqtradeStrategy001TrailingBacktest = false;
    double trailingStopPct = 0.005;
    std::string reportDirectory = "reports/calendar-mwd";
    std::int64_t startTimeMs = -1;
    std::int64_t endTimeMs = 0;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--diagnose") diagnose = true;
        else if (arg == "--backtest-btcusdt") historicalBacktest = true;
        else if (arg == "--calendar-mwd-backtest") calendarBacktest = true;
        else if (arg == "--short-only-backtest") shortOnlyBacktest = true;
        else if (arg == "--full-3y-short-breakout-backtest") fullPeriodShortBreakoutBacktest = true;
        else if (arg == "--freqtrade-strategy001-backtest") freqtradeStrategy001Backtest = true;
        else if (arg == "--freqtrade-strategy001-trailing-backtest") freqtradeStrategy001TrailingBacktest = true;
        else if (arg.rfind("--trailing-stop-pct=", 0) == 0) {
            try {
                std::size_t used = 0;
                trailingStopPct = std::stod(arg.substr(20), &used);
                if (used != arg.size() - 20 || !std::isfinite(trailingStopPct) ||
                    trailingStopPct <= 0.0 || trailingStopPct >= 0.10) {
                    std::cerr << "invalid --trailing-stop-pct value\n";
                    return 2;
                }
            } catch (...) {
                std::cerr << "invalid --trailing-stop-pct value\n";
                return 2;
            }
        }
        else if (arg.rfind("--report-dir=", 0) == 0) reportDirectory = arg.substr(13);
        else if (arg == "--shared-portfolio-tournament") {
            historicalBacktest = true;
            sharedTournamentOnly = true;
        }
        else if (arg.rfind("--start-ms=", 0) == 0) {
            if (!parseInt64Arg(arg.substr(11), startTimeMs)) {
                std::cerr << "invalid --start-ms value\n";
                return 2;
            }
        } else if (arg.rfind("--end-ms=", 0) == 0) {
            if (!parseInt64Arg(arg.substr(9), endTimeMs)) {
                std::cerr << "invalid --end-ms value\n";
                return 2;
            }
        } else if (arg.rfind("--cache-dir=", 0) == 0) {
            cacheDirectory = arg.substr(12);
            if (cacheDirectory.empty()) {
                std::cerr << "empty --cache-dir value\n";
                return 2;
            }
        } else if (arg.rfind("--profile=", 0) == 0) profile = arg.substr(10);
        else if (arg.rfind("--run-mode=", 0) == 0) {
            const auto modeText = arg.substr(11);
            const auto parsed = tryParseRunMode(modeText);
            if (!parsed.has_value()) {
                std::cerr << "invalid run mode: " << modeText
                          << " (expected: paper|shadow|live_readonly|live_trade)\n";
                return 2;
            }
            runMode = parsed.value();
        } else {
            std::cerr << "unknown argument: " << arg << "\n";
            return 2;
        }
    }

    if (calendarBacktest) {
        return research::CalendarBacktestRunner::run(cacheDirectory, reportDirectory);
    }
    if (shortOnlyBacktest) {
        return research::ShortOnlyBacktestRunner::run(cacheDirectory, reportDirectory);
    }
    if (fullPeriodShortBreakoutBacktest) {
        return research::FullPeriodShortBreakoutBacktestRunner::run(cacheDirectory, reportDirectory);
    }
    if (freqtradeStrategy001Backtest) {
        return research::FreqtradeStrategy001BacktestRunner::run(cacheDirectory, reportDirectory);
    }
    if (freqtradeStrategy001TrailingBacktest) {
        return research::FreqtradeStrategy001BacktestRunner::run(
            cacheDirectory, reportDirectory, trailingStopPct);
    }

    if (historicalBacktest) {
        if (startTimeMs <= 0) {
            std::cerr << "usage: binance_trader (--backtest-btcusdt|--shared-portfolio-tournament) --start-ms=UNIX_MS "
                      << "[--end-ms=UNIX_MS] [--cache-dir=PATH]\n";
            return 2;
        }
        return research::OfflineBtcusdtBacktestRunner::run(
            startTimeMs, endTimeMs, cacheDirectory, sharedTournamentOnly);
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
