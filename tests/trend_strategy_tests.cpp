#include "research/TrendPullbackBreakoutStrategy.h"
#include <iostream>
int main(){
 market::KlineSeries m,h1,h4;m.symbol=h1.symbol=h4.symbol="BTCUSDT";m.interval="15m";h1.interval="1h";h4.interval="4h";
 auto add=[](market::KlineSeries& s,int n,long long step,long long duration){for(int i=0;i<n;++i){market::Candle c;c.openTimeMs=i*step;c.closeTimeMs=c.openTimeMs+duration-1;c.open=100+i;c.high=101+i;c.low=99+i;c.close=100.5+i;c.volume=1;s.candles.push_back(c);}};
 add(m,30,900000,900000);add(h1,20,3600000,3600000);add(h4,20,14400000,14400000);
 auto signals=research::TrendPullbackBreakoutStrategy().generate(m,h1,h4);
 if(signals.size()!=m.candles.size())return 1;for(const auto& s:signals)if(s.valid)return 2;
 std::cout<<"trend strategy tests passed\n";return 0;
}
