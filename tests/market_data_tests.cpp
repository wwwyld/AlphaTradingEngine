#include "market/BinanceKlineClient.h"

#include <cmath>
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

    market::KlineSeries invalid;
    if (market::BinanceKlineClient::parseResponse("{}", "BTCUSDT", "15m", invalid, error)) return 5;
    if (market::BinanceKlineClient::parseResponse(fixture, "BTCUSDT", "7m", invalid, error)) return 6;

    const std::string badOhlc =
        "[[1000,\"100\",\"98\",\"99\",\"101\",\"1\",1999,\"100\",1,\"0.5\",\"50\",\"0\"]]";
    if (market::BinanceKlineClient::parseResponse(badOhlc, "BTCUSDT", "15m", invalid, error)) return 7;

    std::cout << "market data tests passed\n";
    return 0;
}
