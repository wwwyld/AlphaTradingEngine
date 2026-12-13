#include "core/BinanceMarkPriceSource.h"
#include "core/BinanceMultiTimeframeMarketDataSource.h"
#include "core/CsvMarketDataSource.h"
#include "core/Engine.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>

class NeverStartSource final : public IMarketDataSource {
public:
    bool start() override { started = true; return true; }
    std::optional<MarketData> next() override { return std::nullopt; }
    std::string lastError() const override { return {}; }
    bool started = false;
};

int main() {
    const std::string path = "test_market_data.csv";
    {
        std::ofstream out(path);
        out << "# fixture\n";
        out << "symbol,mark_price,funding_rate,timestamp\n";
        out << "ETHUSDT,2500.5,-0.0007,1797033600\n";
    }

    CsvMarketDataSource source(path);
    if (!source.start()) return 1;
    const auto tick = source.next();
    if (!tick || tick->symbol != "ETHUSDT" || tick->markPrice != 2500.5 ||
        tick->timestamp != "1797033600") return 2;
    if (source.next().has_value()) return 3;
    std::remove(path.c_str());

    const std::string payload =
        R"({"symbol":"BTCUSDT","markPrice":"67234.50","lastFundingRate":"0.00010000","time":1797033600123})";
    MarketData liveTick;
    std::string parseError;
    if (!BinanceMarkPriceSource::parseResponse(payload, "BTCUSDT", liveTick, parseError)) return 4;
    if (liveTick.symbol != "BTCUSDT" || std::abs(liveTick.markPrice - 67234.50) > 1e-9 ||
        std::abs(liveTick.fundingRate - 0.0001) > 1e-12 ||
        liveTick.timestamp != "1797033600") return 5;
    if (BinanceMarkPriceSource::parseResponse(payload, "ETHUSDT", liveTick, parseError)) return 6;
    if (BinanceMarkPriceSource::parseResponse(
            R"({"symbol":"BTCUSDT","markPrice":"NaN","lastFundingRate":"0","time":1797033600123})",
            "BTCUSDT", liveTick, parseError)) return 7;

    if (!BinanceMarkPriceSource::isFreshTimestamp("995", 1000, 10)) return 8;
    if (BinanceMarkPriceSource::isFreshTimestamp("989", 1000, 10)) return 9;
    if (BinanceMarkPriceSource::isFreshTimestamp("1003", 1000, 10)) return 10;
    if (BinanceMarkPriceSource::isFreshTimestamp("bad", 1000, 10)) return 11;

    BinanceMarkPriceSource invalidSymbol("ETHUSDT");
    if (invalidSymbol.start()) return 12;

    auto never = std::make_unique<NeverStartSource>();
    auto* neverPtr = never.get();
    Engine engine("default", RunMode::LIVE_TRADE, std::move(never));
    if (std::abs(engine.accountSnapshot().cash - 100.0) > 1e-9 ||
        std::abs(engine.accountSnapshot().equity - 100.0) > 1e-9 ||
        std::abs(engine.accountSnapshot().available - 100.0) > 1e-9) return 13;

    int events = 0;
    engine.eventBus.subscribe([&](const Event&) { ++events; });
    engine.run();
    if (neverPtr->started) return 14;
    if (events == 0) return 15;

    std::cout << "market data, mark-price parser, timestamp freshness, 100 USDT paper account "
                 "and live fail-closed tests passed\n";
    return 0;
}
