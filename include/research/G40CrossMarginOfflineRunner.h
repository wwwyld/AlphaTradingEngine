#pragma once

#include "exchange/KlineCsvCache.h"
#include "research/G40CrossMarginReport.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace research {

class G40CrossMarginOfflineRunner {
public:
    static int run(std::int64_t startMs, std::int64_t requestedEndMs,
                   const std::string& cacheDirectory,
                   const std::string& reportDirectory = "reports/g40",
                   double maxStopRiskFraction = 0.0,
                   bool requireWeekly12MomentumBearish = false,
                   bool requireWeekly4And12MomentumBearish = false) {
        const auto path = [&](const char* name) {
            return (std::filesystem::path(cacheDirectory) / name).string();
        };
        market::KlineSeries trade, m15, h1, h4, mark;
        std::string error;
        if (!exchange::KlineCsvCache::load(path("BTCUSDT_1m.csv"), trade, &error) ||
            !exchange::KlineCsvCache::load(path("BTCUSDT_15m.csv"), m15, &error) ||
            !exchange::KlineCsvCache::load(path("BTCUSDT_1h.csv"), h1, &error) ||
            !exchange::KlineCsvCache::load(path("BTCUSDT_4h.csv"), h4, &error) ||
            !exchange::KlineCsvCache::load(path("BTCUSDT_markPrice_1m.csv"), mark, &error)) {
            std::cerr << "[G40 FAIL] local trade/mark cache: " << error << '\n';
            return 3;
        }
        if (trade.symbol != "BTCUSDT" || trade.interval != "1m" ||
            mark.symbol != "BTCUSDT" || mark.interval != "1m" ||
            m15.symbol != "BTCUSDT" || m15.interval != "15m" ||
            h1.symbol != "BTCUSDT" || h1.interval != "1h" ||
            h4.symbol != "BTCUSDT" || h4.interval != "4h") {
            std::cerr << "[G40 FAIL] cache symbol or interval mismatch\n";
            return 3;
        }

        std::vector<FundingEvent> allFunding;
        std::ifstream fundingInput(path("funding_events.csv"));
        std::string line;
        if (!fundingInput || !std::getline(fundingInput, line))
            return fail("funding_events.csv missing", 4);
        stripCr(line);
        if (line != "timestamp_ms,mark_price_source_time_ms,mark_price_1m_open,funding_rate,mark_price_lag_ms")
            return fail("funding_events.csv header mismatch", 4);
        while (std::getline(fundingInput, line)) {
            stripCr(line);
            if (line.empty()) continue;
            const auto fields = split(line);
            if (fields.size() != 5) return fail("malformed funding row", 4);
            try {
                const auto ts = std::stoll(fields[0]);
                const auto sourceTs = std::stoll(fields[1]);
                const auto markPrice = std::stod(fields[2]);
                const auto rate = std::stod(fields[3]);
                const auto lag = std::stoll(fields[4]);
                const auto minuteOpen = ts - ts % 60000;
                if (ts <= 0 || sourceTs != minuteOpen || ts < sourceTs ||
                    ts - sourceTs != lag || lag < 0 || lag > 120000 ||
                    !std::isfinite(markPrice) || markPrice <= 0.0 ||
                    !std::isfinite(rate))
                    return fail("invalid funding event row", 4);
                allFunding.push_back({minuteOpen, markPrice, rate});
            } catch (...) { return fail("invalid funding numeric field", 4); }
        }
        if (allFunding.empty() || !std::is_sorted(allFunding.begin(), allFunding.end(),
            [](const FundingEvent& a, const FundingEvent& b) {
                return a.timestampMs < b.timestampMs;
            }))
            return fail("funding events empty or unordered", 4);

        G40CrossMarginConfig config;
        config.maxStopRiskFraction = maxStopRiskFraction;
        config.requireWeekly12MomentumBearish = requireWeekly12MomentumBearish;
        config.requireWeekly4And12MomentumBearish = requireWeekly4And12MomentumBearish;
        if (!loadBrackets(path("BTCUSDT_margin_brackets.csv"), config, error)) {
            std::cerr << "[G40 BLOCKED] " << error << '\n'
                      << "Required CSV header: notional_floor,notional_cap,maintenance_margin_rate,maintenance_amount,liquidation_fee_rate\n"
                      << "Supply the documented BTCUSDT tier schedule; do not substitute guessed tiers.\n";
            return 12;
        }

        // Funding settles on discrete schedule timestamps (usually every 8h);
        // its final event is not the end of market-data coverage.
        const auto dataEnd = std::min({
            trade.candles.back().closeTimeMs,
            mark.candles.back().closeTimeMs,
            m15.candles.back().closeTimeMs
        });
        const auto cutoff = requestedEndMs > 0
            ? std::min(dataEnd, requestedEndMs) : dataEnd;
        if (startMs <= 0 || cutoff <= startMs)
            return fail("requested G40 window outside local cache coverage", 2);

        const auto trimExecution = [&](market::KlineSeries& series) {
            series.candles.erase(std::remove_if(series.candles.begin(), series.candles.end(),
                [&](const market::Candle& c) {
                    return c.openTimeMs < startMs || c.closeTimeMs > cutoff;
                }), series.candles.end());
        };
        trimExecution(trade);
        trimExecution(mark);
        const auto trimWarmup = [&](market::KlineSeries& series) {
            series.candles.erase(std::remove_if(series.candles.begin(), series.candles.end(),
                [&](const market::Candle& c) { return c.closeTimeMs > cutoff; }),
                series.candles.end());
        };
        trimWarmup(m15); trimWarmup(h1); trimWarmup(h4);
        if (trade.candles.empty() || trade.candles.size() != mark.candles.size() ||
            m15.candles.size() < 2 || h1.candles.size() < 216 ||
            h4.candles.size() < 216 ||
            trade.candles.front().openTimeMs != startMs ||
            trade.candles.back().closeTimeMs < cutoff) {
            return fail("G40 data window lacks exact trade/mark coverage or MTF warmup", 5);
        }
        for (std::size_t i = 0; i < trade.candles.size(); ++i) {
            if (trade.candles[i].openTimeMs != mark.candles[i].openTimeMs ||
                trade.candles[i].closeTimeMs != mark.candles[i].closeTimeMs ||
                (i && trade.candles[i].openTimeMs -
                      trade.candles[i - 1].openTimeMs != 60000))
                return fail("G40 trade/mark minute continuity mismatch", 5);
        }

        std::cout << "[G40] execution window UTC ms: "
                  << trade.candles.front().openTimeMs << " .. "
                  << trade.candles.back().closeTimeMs << '\n'
                  << "[G40] execution minutes: " << trade.candles.size()
                  << " | mark minutes: " << mark.candles.size()
                  << " | M15 warmup bars: " << m15.candles.size() << '\n'
                  << "[G40] initial wallet: " << config.initialWalletBalance
                  << " USDT | target leverage ceiling: " << config.targetLeverage << "x"
                  << " | stop-risk cap: " << config.maxStopRiskFraction * 100.0 << "%"
                  << " | weekly-12w bearish gate: "
                  << (config.requireWeekly12MomentumBearish ? "on" : "off")
                  << " | weekly-4w+12w bearish gate: "
                  << (config.requireWeekly4And12MomentumBearish ? "on" : "off") << '\n'
                  << "[G40] dated margin schedules loaded: " << config.tierSchedules.size()
                  << " | first effective ms: " << config.tierSchedules.front().effectiveFromMs
                  << " | first liquidation fee rate: "
                  << config.tierSchedules.front().liquidationFeeRate << '\n';

        std::vector<std::int64_t> unavailableMarkOpenTimes;
        std::ifstream gapInput(path("BTCUSDT_markPrice_1m_gaps.csv"));
        if (!gapInput || !std::getline(gapInput, line))
            return fail("mark-price gap manifest missing or malformed", 5);
        stripCr(line);
        if (line != "timestamp_ms,method")
            return fail("mark-price gap manifest missing or malformed", 5);
        while (std::getline(gapInput, line)) {
            stripCr(line);
            if (line.empty()) continue;
            const auto fields = split(line);
            if (fields.size() != 2 ||
                fields[1] != "unavailable_official_mark_kline")
                return fail("unknown mark-price gap manifest method", 5);
            try { unavailableMarkOpenTimes.push_back(std::stoll(fields[0])); }
            catch (...) { return fail("invalid mark-price gap timestamp", 5); }
        }
        unavailableMarkOpenTimes.erase(
            std::remove_if(unavailableMarkOpenTimes.begin(),
                           unavailableMarkOpenTimes.end(),
                [&](std::int64_t ts) {
                    return ts < trade.candles.front().openTimeMs ||
                           ts > trade.candles.back().openTimeMs;
                }), unavailableMarkOpenTimes.end());

        G40CrossMarginShortBacktest backtest;
        auto result = backtest.runG9(
            trade, mark, m15, h1, h4, allFunding, config,
            unavailableMarkOpenTimes);
        if (!result.valid) {
            std::cerr << "[G40 FAIL] " << result.error << '\n';
            return 6;
        }
        result.unavailableMarkPriceMinutes = unavailableMarkOpenTimes.size();
        if (!G40CrossMarginReport::write(reportDirectory, trade, mark, result, &error)) {
            std::cerr << "[G40 FAIL] report export: " << error << '\n';
            return 7;
        }
        std::error_code copyError;
        std::filesystem::copy_file(
            path("BTCUSDT_markPrice_1m_gaps.csv"),
            std::filesystem::path(reportDirectory) / "G40_mark_price_gaps.csv",
            std::filesystem::copy_options::overwrite_existing, copyError);
        if (copyError) return fail("cannot copy G40 mark-price gap manifest", 7);
        std::cout << "[G40 COMPLETE] unavailable official mark-price minutes: "
                  << result.unavailableMarkPriceMinutes
                  << " | G9 short signals: " << result.sourceG9ShortSignals
                  << " | adapted orders: " << result.adapterShortOrders
                  << " | accepted entries: " << result.execution.acceptedEntries
                  << " | liquidations: " << result.execution.liquidationCount
                  << " | final wallet: " << result.execution.finalWalletBalance
                  << " USDT | net return: "
                  << (result.execution.finalWalletBalance /
                      result.execution.initialWalletBalance - 1.0) * 100.0
                  << "% | max DD: " << result.execution.maxDrawdown * 100.0
                  << "%\n"
                  << "[G40] reports: " << reportDirectory << '\n';
        return 0;
    }

private:
    static int fail(const char* message, int code) {
        std::cerr << "[G40 FAIL] " << message << '\n';
        return code;
    }
    static void stripCr(std::string& s) {
        if (!s.empty() && s.back() == '\r') s.pop_back();
    }
    static std::vector<std::string> split(const std::string& s) {
        std::vector<std::string> fields;
        std::size_t begin = 0;
        for (;;) {
            const auto end = s.find(',', begin);
            fields.push_back(s.substr(begin, end == std::string::npos
                ? std::string::npos : end - begin));
            if (end == std::string::npos) break;
            begin = end + 1;
        }
        return fields;
    }
    static bool loadBrackets(const std::string& file,
                             G40CrossMarginConfig& config,
                             std::string& error) {
        std::ifstream input(file);
        std::string line;
        if (!input || !std::getline(input, line)) {
            error = "missing BTCUSDT_margin_brackets.csv";
            return false;
        }
        stripCr(line);
        if (line != "effective_from_ms,affects_existing_positions,notional_floor,notional_cap,maintenance_margin_rate,maintenance_amount,liquidation_fee_rate") {
            error = "margin bracket CSV header mismatch";
            return false;
        }
        while (std::getline(input, line)) {
            stripCr(line);
            if (line.empty()) continue;
            const auto f = split(line);
            if (f.size() != 7) { error = "malformed margin bracket row"; return false; }
            try {
                const auto effective = std::stoll(f[0]);
                const int affectsExisting = std::stoi(f[1]);
                CrossMarginBracket bracket;
                bracket.notionalFloor = std::stod(f[2]);
                bracket.notionalCap = std::stod(f[3]);
                bracket.maintenanceMarginRate = std::stod(f[4]);
                bracket.maintenanceAmount = std::stod(f[5]);
                const double fee = std::stod(f[6]);
                if (effective <= 0 || (affectsExisting != 0 && affectsExisting != 1) ||
                    !std::isfinite(fee) || fee < 0.0 || fee > 0.1) {
                    error = "invalid effective timestamp or liquidation fee";
                    return false;
                }
                if (config.tierSchedules.empty() ||
                    config.tierSchedules.back().effectiveFromMs != effective) {
                    if (!config.tierSchedules.empty() &&
                        effective <= config.tierSchedules.back().effectiveFromMs) {
                        error = "margin schedule timestamps must be strictly increasing";
                        return false;
                    }
                    G40MarginTierSchedule schedule;
                    schedule.effectiveFromMs = effective;
                    schedule.liquidationFeeRate = fee;
                    schedule.affectsExistingPositions = affectsExisting == 1;
                    config.tierSchedules.push_back(std::move(schedule));
                } else if (config.tierSchedules.back().affectsExistingPositions !=
                               (affectsExisting == 1) ||
                           std::abs(config.tierSchedules.back().liquidationFeeRate - fee) > 1e-12) {
                    error = "liquidation fee must be constant within one effective schedule";
                    return false;
                }
                config.tierSchedules.back().brackets.push_back(bracket);
            } catch (...) { error = "invalid margin bracket numeric field"; return false; }
        }
        if (config.tierSchedules.empty()) {
            error = "empty BTCUSDT dated margin tier schedule";
            return false;
        }
        for (const auto& schedule : config.tierSchedules) {
            if (!validCrossMarginBrackets(schedule.brackets)) {
                error = "one dated BTCUSDT margin tier schedule is incomplete or invalid";
                return false;
            }
        }
        return true;
    }
};

} // namespace research
