#include "exchange/BinanceWebSocketKlineParser.h"
#include <iostream>

int main() {
    const std::string raw = R"({"stream":"btcusdt@kline_15m","data":{"e":"kline","E":1700000000123,"s":"BTCUSDT","k":{"t":1699999100000,"T":1700000000000,"s":"BTCUSDT","i":"15m","o":"65000","c":"65100","h":"65200","l":"64900","v":"12.5","x":true}}})";
    const auto event = exchange::parseBinanceWebSocketKline(raw);
    if (!event || !event->closed || event->symbol != "BTCUSDT" ||
        event->interval != "15m" || event->candle.openTimeMs != 1699999100000LL ||
        event->candle.close != 65100.0) {
        std::cerr << "closed kline parse failed\n";
        return 1;
    }

    const std::string forming = R"({"e":"kline","E":1700000000123,"s":"BTCUSDT","k":{"t":1699999100000,"T":1700000000000,"s":"BTCUSDT","i":"15m","o":"65000","c":"65100","h":"65200","l":"64900","v":"12.5","x":false}})";
    const auto open = exchange::parseBinanceWebSocketKline(forming);
    if (!open || open->closed) return 2;

    if (exchange::parseBinanceWebSocketKline(R"({"e":"aggTrade","E":1})")) return 3;
    if (exchange::parseBinanceWebSocketKline(R"({"e":"kline","E":1,"s":"ETHUSDT","k":{"t":1,"T":2,"s":"ETHUSDT","i":"15m","o":"1","c":"1","h":"1","l":"1","v":"1","x":true}})")) return 4;
    if (exchange::parseBinanceWebSocketKline(R"({"e":"kline","E":1,"s":"BTCUSDT","k":{"t":1,"T":2,"s":"BTCUSDT","i":"15m","o":"1","c":"1","h":"0.5","l":"0.8","v":"1","x":true}})")) return 5;
    std::cout << "websocket kline parser tests passed\n";
    return 0;
}
