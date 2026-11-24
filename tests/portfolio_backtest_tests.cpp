#include "research/PortfolioBacktestEngine.h"
#include <cmath>
#include <iostream>

static market::Candle candle(long long t, double o, double h, double l, double c) {
    market::Candle x; x.openTimeMs=t; x.closeTimeMs=t+899999;
    x.open=o; x.high=h; x.low=l; x.close=c; x.volume=1.0; return x;
}
int main() {
    market::KlineSeries s; s.symbol="BTCUSDT"; s.interval="15m";
    s.candles={candle(0,100,101,99,100),candle(900000,100,106,99,104),
               candle(1800000,104,105,102,103)};
    std::vector<research::BacktestSignal> sig(3);
    sig[0]={research::TradeSide::Long,98,105,true};
    market::FundingRateSeries funding; funding.symbol="BTCUSDT";
    research::PortfolioBacktestConfig cfg; cfg.initialBalance=100; cfg.riskFraction=.01;
    cfg.maxLeverage=1; cfg.takerFeeRate=0; cfg.slippageBps=0;
    const auto r=research::PortfolioBacktestEngine(cfg).run(s,funding,sig);
    if(!r.valid || r.trades!=1 || r.tradeLog[0].exitReason!="take_profit") return 1;\n    if(r.tradeLog[0].entryTimeMs!=900000) return 5; // next-bar open fill
    if(std::abs(r.finalBalance-102.5)>1e-9) { std::cerr<<r.finalBalance; return 2; }

    // If stop and target are both inside one OHLC bar, conservative execution chooses stop.
    s.candles[1]=candle(900000,100,106,97,103);
    const auto both=research::PortfolioBacktestEngine(cfg).run(s,funding,sig);
    if(!both.valid || both.trades!=1 || both.tradeLog[0].exitReason!="stop_loss") return 3;

    // Positive funding is paid by longs and received by shorts when held through settlement.
    market::FundingRateSeries f; f.symbol="BTCUSDT";
    f.rates.push_back({1000000,0.001,100.0});
    const auto funded=research::PortfolioBacktestEngine(cfg).run(s,f,sig);
    if(!funded.valid || funded.totalFunding>=0.0) return 4;\n    if(std::abs(funded.totalFunding + 0.05)>1e-9) return 6;\n    if(std::abs(funded.finalBalance - 98.95)>1e-9) return 7; // funding applied once, not twice
    std::cout<<"portfolio backtest tests passed\n";
    return 0;
}
