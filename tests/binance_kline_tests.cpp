#include "market/BinanceKlineParser.h"
#include <cassert>
#include <iostream>
#include <string>

int main() {
    using market::BinanceKlineParser;
    const std::string one=R"([[0,"100","102","99","101","3",59999,"0",10,"1","0","0"]])";
    auto parsed=BinanceKlineParser::parse(one,"BTCUSDT","1m",60001);
    assert(parsed.ok()); assert(parsed.series.candles.size()==1);
    assert(parsed.series.candles[0].close==101.0);\n    assert(parsed.series.interval=="1m");
    const std::string pretty=R"([
      [0, "100", "102", "99", "101", "3", 59999, "0", 10, "1", "0", "0"]
    ])";
    auto prettyParsed=BinanceKlineParser::parse(pretty,"BTCUSDT","1m",60001);
    assert(prettyParsed.ok()); assert(prettyParsed.series.candles.size()==1);

    auto unfinished=BinanceKlineParser::parse(one,"BTCUSDT","1m",59999);
    assert(!unfinished.ok()); // closeTime must be strictly earlier than now

    const std::string incompleteLast=R"([[0,"100","102","99","101","3",59999,"0",10,"1","0","0"],[60000,"101","103","100","102","2",119999,"0",8,"1","0","0"]])";
    auto filtered=BinanceKlineParser::parse(incompleteLast,"BTCUSDT","1m",90000);
    assert(filtered.ok()); assert(filtered.series.candles.size()==1);

    auto wrongSymbol=BinanceKlineParser::parse(one,"ETHUSDT","1m",60001);
    assert(!wrongSymbol.ok());
    auto malformed=BinanceKlineParser::parse(R"([[0,"100","99","101","100","1",59999,"0",1,"0","0","0"]])","BTCUSDT","1m",60001);
    assert(!malformed.ok());
    auto missingField=BinanceKlineParser::parse(R"([[0,"100","102","99","101","3",59999]])","BTCUSDT","1m",60001);
    assert(!missingField.ok());
    const std::string gap=R"([[0,"100","102","99","101","3",59999,"0",10,"1","0","0"],[120000,"101","103","100","102","2",179999,"0",8,"1","0","0"]])";
    assert(!BinanceKlineParser::parse(gap,"BTCUSDT","1m",200000).ok());
    assert(BinanceKlineParser::intervalMilliseconds("15m")==900000);
    assert(BinanceKlineParser::intervalMilliseconds("1h")==3600000);
    assert(BinanceKlineParser::intervalMilliseconds("4h")==14400000);
    std::cout<<"binance_kline_tests passed\n";
}
