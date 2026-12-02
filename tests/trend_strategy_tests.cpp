#include "research/TrendPullbackBreakoutStrategy.h"
#include <iostream>
int main() {
    market::KlineSeries m15,h1,h4;
    m15.symbol=h1.symbol=h4.symbol="BTCUSDT";
    // Insufficient warm-up history must produce no trades rather than using partial indicators.
    for(int i=0;i<30;++i) {
        market::Candle c; c.openTimeMs=i*900000LL; c.closeTimeMs=c.openTimeMs+899999;
        c.open=100+i; c.high=101+i; c.low=99+i; c.close=100.5+i; c.volume=1;
        m15.candles.push_back(c);
    }
    for(int i=0;i<20;++i) {
        market::Candle c; c.openTimeMs=i*3600000LL; c.closeTimeMs=c.openTimeMs+3599999;
        c.open=100+i; c.high=101+i; c.low=99+i; c.close=100.5+i; c.volume=1;
        h1.candles.push_back(c);
    }
    for(int i=0;i<20;++i) {
        market::Candle c; c.openTimeMs=i*14400000LL; c.closeTimeMs=c.openTimeMs+14399999;
        c.open=100+i; c.high=101+i; c.low=99+i; c.close=100.5+i; c.volume=1;
        h4.candles.push_back(c);
    }
    const auto strategy=research::TrendPullbackBreakoutStrategy();
    const auto signals=strategy.generate(m15,h1,h4);
    if(signals.size()!=m15.candles.size()) return 1;
    for(const auto& s:signals) if(s.valid) return 2;

    // Appending future higher-timeframe candles must not change earlier signals.
    auto futureH1=h1, futureH4=h4;
    for(int i=20;i<24;++i) {
        market::Candle c; c.openTimeMs=i*3600000LL; c.closeTimeMs=c.openTimeMs+3599999;
        c.open=120+i; c.high=121+i; c.low=119+i; c.close=120.5+i; c.volume=1;
        futureH1.candles.push_back(c);
    }
    for(int i=20;i<24;++i) {
        market::Candle c; c.openTimeMs=i*14400000LL; c.closeTimeMs=c.openTimeMs+14399999;
        c.open=120+i; c.high=121+i; c.low=119+i; c.close=120.5+i; c.volume=1;
        futureH4.candles.push_back(c);
    }
    const auto withFuture=strategy.generate(m15,futureH1,futureH4);
    if(withFuture.size()!=signals.size()) return 3;
    for(std::size_t i=0;i<signals.size();++i) {
        if(signals[i].valid!=withFuture[i].valid ||
           signals[i].stopLoss!=withFuture[i].stopLoss ||
           signals[i].takeProfit!=withFuture[i].takeProfit) return 4;
    }

    // Malformed OHLC data must invalidate the series and suppress all signals.
    auto malformed=m15;
    malformed.candles[10].high=malformed.candles[10].low-1.0;
    if(malformed.isValid()) return 5;
    const auto rejected=strategy.generate(malformed,h1,h4);
    for(const auto& s:rejected) if(s.valid) return 6;
    std::cout<<"trend strategy tests passed\n";
    return 0;
}
