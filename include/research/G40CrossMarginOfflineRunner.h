#pragma once

#include "exchange/KlineCsvCache.h"
#include "research/G40CrossMarginReport.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace research {

class G40CrossMarginOfflineRunner {
public:
    static int run(std::int64_t startMs, std::int64_t requestedEndMs,
                   const std::string& cacheDirectory,
                   const std::string& reportDirectory = "reports/g40") {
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
        if (!loadBrackets(path("BTCUSDT_margin_brackets.csv"), config, error)) {
            std::cerr << "[G40 BLOCKED] " << error << '\n'
                      << "Required CSV header: notional_floor,notional_cap,maintenance_margin_rate,maintenance_amount,liquidation_fee_rate\n"
                      << "Supply the documented BTCUSDT tier schedule; do not substitute guessed tiers.\n";
            return 12;
        }

        const auto dataEnd = std::min({
            trade.candles.back().closeTimeMs,
            mark.candles.back().closeTimeMs,
            m15.candles.back().closeTimeMs,
            allFunding.back().timestampMs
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
                  << " USDT | target leverage: " << config.targetLeverage << "x\n"
                  << "[G40] margin tiers loaded: " << config.brackets.size()
                  << " | liquidation fee rate: " << config.liquidationFeeRate << '\n';

        G40CrossMarginShortBacktest backtest;
        const auto result = backtest.runG9(
            trade, mark, m15, h1, h4, allFunding, config);
        if (!result.valid) {
            std::cerr << "[G40 FAIL] " << result.error << '\n';
            return 6;
        }
        if (!G40CrossMarginReport::write(reportDirectory, trade, result, &error)) {
            std::cerr << "[G40 FAIL] report export: " << error << '\n';
            return 7;
        }
        std::cout << "[G40 COMPLETE] G9 short signals: " << result.sourceG9ShortSignals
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
        if (line != "notional_floor,notional_cap,maintenance_margin_rate,maintenance_amount,liquidation_fee_rate") {
            error = "margin bracket CSV header mismatch";
            return false;
        }
        double liquidationFee = -1.0;
        while (std::getline(input, line)) {
            stripCr(line);
            if (line.empty()) continue;
            const auto f = split(line);
            if (f.size() != 5) { error = "malformed margin bracket row"; return false; }
            try {
                CrossMarginBracket b;
                b.notionalFloor = std::stod(f[0]);
                b.notionalCap = std::stod(f[1]);
                b.maintenanceMarginRate = std::stod(f[2]);
                b.maintenanceAmount = std::stod(f[3]);
                const double fee = std::stod(f[4]);
                if (!std::isfinite(fee) || fee < 0.0 || fee > 0.1 ||
                    (liquidationFee >= 0.0 && std::abs(fee - liquidationFee) > 1e-12)) {
                    error = "inconsistent or invalid liquidation fee rate";
                    return false;
                }
                liquidationFee = fee;
                config.brackets.push_back(b);
            } catch (...) { error = "invalid margin bracket numeric field"; return false; }
        }
        if (config.brackets.empty() || liquidationFee < 0.0 ||
            !validCrossMarginBrackets(config.brackets)) {
            error = "empty or invalid BTCUSDT margin tier schedule";
            return false;
        }
        config.liquidationFeeRate = liquidationFee;
        return true;
    }
};

} // namespace research
