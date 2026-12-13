#include "core/RiskManager.h"
#include "strategies/TrendPullbackBreakoutStrategy.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>
namespace {
Candle makeCandle(double open,double close) {
    Candle c;
    c.open=open; c.close=close;
    c.high=std::max(open,close)+0.15;
    c.low=std::min(open,close)-0.15;
    return c;
}
std::vector<Candle> rising(std::size_t n,double step) {
    std::vector<Candle> out;
    for(std::size_t i=0;i<n;++i) {
        const double close=100.0+static_cast<double>(i)*step;
        out.push_back(makeCandle(close-0.05,close));
    }
    return out;
}
}
int main() {
    TrendPullbackBreakoutStrategy strategy;
    MarketData data;
    data.symbol="BTCUSDT"; data.markPrice=103.5; data.timestamp="1797033600";
    data.candles4h=rising(60,0.2);
    data.candles1h=rising(60,0.15);
    data.candles15m=rising(30,0.1);
    data.candles15m[26]=makeCandle(102.4,102.3);
    data.candles15m[27]=makeCandle(102.35,102.45);
    data.candles15m[28]=makeCandle(102.45,102.5);
    data.candles15m[29]=makeCandle(103.0,103.5);
    data.candles15m[29].high=103.6;
    for(std::size_t i=0;i<data.candles15m.size();++i)
        data.candles15m[i].openTimeMs=1797033600000LL+static_cast<std::int64_t>(i)*900000LL;
    auto signal=strategy.onMarketData(data);
    if(!signal || signal->action!=SignalAction::BUY || signal->stopPrice<=0.0 || signal->qty!=0.0 ||
       signal->signalCandleOpenTimeMs!=data.candles15m.back().openTimeMs) {
        std::cerr<<"long trend/pullback/breakout signal test failed\n"; return 1;
    }
    if (strategy.onMarketData(data).has_value()) return 8;

    RiskManager risk;
    const auto sized=risk.evaluateSized(*signal,data.markPrice,0.0,100.0,1797033600);
    if(!sized.approved || sized.quantity<=0.0) {
        std::cerr<<"risk sizing rejected valid setup: "<<sized.reason<<"\n"; return 2;
    }
    if(sized.quantity*data.markPrice>100.0+1e-8) return 3;
    const double stopRisk=sized.quantity*(data.markPrice-signal->stopPrice);
    if(stopRisk>1.0+1e-8) return 4;
    Signal invalidStop=*signal; invalidStop.stopPrice=data.markPrice;
    if(risk.evaluateSized(invalidStop,data.markPrice,0.0,100.0,1797033601).approved) return 5;
    if(risk.evaluateSized(*signal,data.markPrice,0.0,0.0,1797033602).approved) return 6;
    MarketData insufficient=data; insufficient.candles4h.resize(20);
    if(strategy.onMarketData(insufficient).has_value()) return 7;
    std::cout<<"multi-timeframe strategy and risk sizing tests passed\n";
    return 0;
}
