#include "research/TrendPullbackBreakoutStrategy.h"
#include <iostream>
int main() {
    market::KlineSeries m15,h1,h4;
    m15.symbol=h1.symbol=h4.symbol="BTCUSDT";
    m15.interval="15m"; h1.interval="1h"; h4.interval="4h";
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
    const auto signals=research::TrendPullbackBreakoutStrategy().generate(m15,h1,h4);
    if(signals.size()!=m15.candles.size()) return 1;
    for(const auto& s:signals) if(s.valid) return 2;
    std::cout<<"trend strategy tests passed\n";
    return 0;
}
