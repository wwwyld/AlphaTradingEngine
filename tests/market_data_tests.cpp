#include "market/BinanceKlineClient.h"
#include "market/CandleCsvStore.h"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>

int main() {
    const std::string fixture =
        "[[1000,\"100.0\",\"105.0\",\"99.0\",\"103.0\",\"12.5\","
        "1999,\"1280.0\",42,\"7.0\",\"720.0\",\"0\"],"
        "[2000,\"103.0\",\"106.0\",\"102.0\",\"104.0\",\"8.0\","
        "2999,\"832.0\",31,\"4.0\",\"416.0\",\"0\"]]";

    market::KlineSeries series;
    std::string error;
    if (!market::BinanceKlineClient::parseResponse(fixture, "BTCUSDT", "15m", series, error)) {
        std::cerr << "valid fixture rejected: " << error << "\n";
        return 1;
    }
    if (series.candles.size() != 2 || !series.isValid()) return 2;
    if (std::fabs(series.candles[0].close - 103.0) > 1e-12) return 3;
    if (series.candles[1].tradeCount != 31) return 4;
    market::KlineSeries contiguous = series;
    contiguous.interval = "15m";
    contiguous.candles[0].openTimeMs = 0;
    contiguous.candles[1].openTimeMs = 900000;
    if (!contiguous.hasContinuousTimestamps()) return 12;
    contiguous.candles[1].openTimeMs = 900001;
    if (contiguous.hasContinuousTimestamps()) return 13;

    market::KlineSeries invalid;
    if (market::BinanceKlineClient::parseResponse("{}", "BTCUSDT", "15m", invalid, error)) return 5;
    if (market::BinanceKlineClient::parseResponse(fixture, "BTCUSDT", "7m", invalid, error)) return 6;

    const std::string badOhlc =
        "[[1000,\"100\",\"98\",\"99\",\"101\",\"1\",1999,\"100\",1,\"0.5\",\"50\",\"0\"]]";
    if (market::BinanceKlineClient::parseResponse(badOhlc, "BTCUSDT", "15m", invalid, error)) return 7;

    const std::string csvPath = "market_data_roundtrip_test.csv";
    if (!market::CandleCsvStore::save(csvPath, series, error)) {
        std::cerr << "CSV save failed: " << error << "\n";
        return 8;
    }
    market::KlineSeries loaded;
    if (!market::CandleCsvStore::load(csvPath, "BTCUSDT", "15m", loaded, error)) {
        std::cerr << "CSV load failed: " << error << "\n";
        std::remove(csvPath.c_str());
        return 9;
    }
    std::remove(csvPath.c_str());
    if (loaded.candles.size() != series.candles.size()) return 10;
    if (std::fabs(loaded.candles[1].close - series.candles[1].close) > 1e-12) return 11;

    std::cout << "market data tests passed\n";
    return 0;
}
