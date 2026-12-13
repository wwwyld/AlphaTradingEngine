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
        R"({"symbol":"BTCUSDT","markPrice":"67234.50","lastFundingRate":"0.00010000","time":1797033600123,"nextFundingTime":1797062400000})";
    MarketData liveTick;
    std::string parseError;
    if (!BinanceMarkPriceSource::parseResponse(payload, "BTCUSDT", liveTick, parseError)) return 4;
    if (liveTick.symbol != "BTCUSDT" || std::abs(liveTick.markPrice - 67234.50) > 1e-9 ||
        std::abs(liveTick.fundingRate - 0.0001) > 1e-12 ||
        liveTick.timestamp != "1797033600" || liveTick.nextFundingTimeMs != 1797062400000) return 5;
    if (BinanceMarkPriceSource::parseResponse(payload, "ETHUSDT", liveTick, parseError)) return 6;
    if (BinanceMarkPriceSource::parseResponse(
            R"({"symbol":"BTCUSDT","markPrice":"NaN","lastFundingRate":"0","time":1797033600123,"nextFundingTime":1797062400000})",
            "BTCUSDT", liveTick, parseError)) return 7;

    if (!BinanceMarkPriceSource::isFreshTimestamp("995", 1000, 10)) return 8;
    if (BinanceMarkPriceSource::isFreshTimestamp("989", 1000, 10)) return 9;
    if (BinanceMarkPriceSource::isFreshTimestamp("1003", 1000, 10)) return 10;
    if (BinanceMarkPriceSource::isFreshTimestamp("bad", 1000, 10)) return 11;

    BinanceMarkPriceSource invalidSymbol("ETHUSDT");
    if (invalidSymbol.start()) return 12;

    const std::string klines = R"([[1797033600000,"100.0","102.0","99.0","101.0","12.5",1797034499999],[1797034500000,"101.0","103.0","100.0","102.0","13.5",1797035399999]])";
    std::vector<Candle> parsedCandles;
    if (!BinanceMultiTimeframeMarketDataSource::parseKlines(klines, parsedCandles, parseError)) return 16;
    if (parsedCandles.size() != 2 || parsedCandles[1].close != 102.0 || parsedCandles[0].volume != 12.5) return 17;
    const std::string badKlines = R"([[1797033600000,"100.0","99.0","99.5","101.0","12.5",1797034499999]])";
    if (BinanceMultiTimeframeMarketDataSource::parseKlines(badKlines, parsedCandles, parseError)) return 18;
    Candle recent; recent.closeTimeMs = 950000;
    if (!BinanceMultiTimeframeMarketDataSource::hasRecentClosedCandle({recent},1000000,900000)) return 19;
    if (BinanceMultiTimeframeMarketDataSource::hasRecentClosedCandle({recent},2000000,900000)) return 20;
    recent.closeTimeMs = 1000001;
    if (BinanceMultiTimeframeMarketDataSource::hasRecentClosedCandle({recent},1000000,900000)) return 21;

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
