#include "research/TrendPullbackBreakoutStrategy.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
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
    // A breakout-retest signal must not fire on the breakout candle. It may
    // fire only after a later 15m candle retests and reclaims the breakout level.
    market::KlineSeries longM15, longH1, longH4;
    longM15.symbol = longH1.symbol = longH4.symbol = "BTCUSDT";
    longM15.interval = "15m"; longH1.interval = "1h"; longH4.interval = "4h";
    for (int i = 0; i < 900; ++i) {
        const double close = 100.0 + 0.1 * i;
        const auto open = static_cast<std::int64_t>(i) * 900000LL;
        longM15.candles.push_back(
            {open, open + 899999, close - 0.05, close + 0.15,
             close - 0.15, close, 1.0});
    }
    for (int i = 0; i < 240; ++i) {
        const double close = 100.0 + 0.3 * i;
        const auto open = static_cast<std::int64_t>(i) * 3600000LL;
        longH1.candles.push_back(
            {open, open + 3599999, close - 0.05, close + 0.2,
             close - 0.2, close, 1.0});
    }
    for (int i = 0; i < 60; ++i) {
        const double close = 100.0 + 1.2 * i;
        const auto open = static_cast<std::int64_t>(i) * 14400000LL;
        longH4.candles.push_back(
            {open, open + 14399999, close - 0.05, close + 0.2,
             close - 0.2, close, 1.0});
    }
    double longBreakoutLevel = 0.0;
    for (int j = 830; j < 850; ++j)
        longBreakoutLevel = std::max(longBreakoutLevel, longM15.candles[j].high);
    auto& longBreakoutBar = longM15.candles[850];
    longBreakoutBar.close = longBreakoutLevel + 0.20;
    longBreakoutBar.open = longBreakoutLevel + 0.10;
    longBreakoutBar.high = longBreakoutBar.close + 0.15;
    longBreakoutBar.low = longBreakoutBar.close - 0.15;
    auto& longRetestBar = longM15.candles[851];
    longRetestBar.open = longBreakoutLevel + 0.05;
    longRetestBar.low = longBreakoutLevel + 0.01;
    longRetestBar.close = longBreakoutLevel + 0.10;
    longRetestBar.high = longRetestBar.close + 0.15;

    research::TrendPullbackBreakoutConfig retestConfig;
    retestConfig.entryMode = research::TrendEntryMode::BreakoutRetestOnly;
    retestConfig.breakoutRetestMaxWaitBars = 8;
    const auto longRetestSignals =
        research::TrendPullbackBreakoutStrategy(retestConfig).generate(
            longM15, longH1, longH4);
    if (longRetestSignals[850].valid || !longRetestSignals[851].valid ||
        longRetestSignals[851].side != research::TradeSide::Long ||
        !longRetestSignals[851].breakoutConfirmed ||
        !longRetestSignals[851].pullbackDetected ||
        std::abs(longRetestSignals[851].priorHigh - longBreakoutLevel) > 1e-9)
        return 3;

    // The short path is symmetric: confirm a downside break, then retest from below.
    market::KlineSeries shortM15, shortH1, shortH4;
    shortM15.symbol = shortH1.symbol = shortH4.symbol = "BTCUSDT";
    shortM15.interval = "15m"; shortH1.interval = "1h"; shortH4.interval = "4h";
    for (int i = 0; i < 900; ++i) {
        const double close = 200.0 - 0.1 * i;
        const auto open = static_cast<std::int64_t>(i) * 900000LL;
        shortM15.candles.push_back(
            {open, open + 899999, close + 0.05, close + 0.15,
             close - 0.15, close, 1.0});
    }
    for (int i = 0; i < 240; ++i) {
        const double close = 200.0 - 0.3 * i;
        const auto open = static_cast<std::int64_t>(i) * 3600000LL;
        shortH1.candles.push_back(
            {open, open + 3599999, close + 0.05, close + 0.2,
             close - 0.2, close, 1.0});
    }
    for (int i = 0; i < 60; ++i) {
        const double close = 200.0 - 1.2 * i;
        const auto open = static_cast<std::int64_t>(i) * 14400000LL;
        shortH4.candles.push_back(
            {open, open + 14399999, close + 0.05, close + 0.2,
             close - 0.2, close, 1.0});
    }
    double shortBreakoutLevel = std::numeric_limits<double>::infinity();
    for (int j = 830; j < 850; ++j)
        shortBreakoutLevel = std::min(shortBreakoutLevel, shortM15.candles[j].low);
    auto& shortBreakoutBar = shortM15.candles[850];
    shortBreakoutBar.close = shortBreakoutLevel - 0.20;
    shortBreakoutBar.open = shortBreakoutLevel - 0.10;
    shortBreakoutBar.low = shortBreakoutBar.close - 0.15;
    shortBreakoutBar.high = shortBreakoutBar.close + 0.15;
    auto& shortRetestBar = shortM15.candles[851];
    shortRetestBar.open = shortBreakoutLevel - 0.05;
    shortRetestBar.high = shortBreakoutLevel - 0.01;
    shortRetestBar.close = shortBreakoutLevel - 0.10;
    shortRetestBar.low = shortRetestBar.close - 0.15;
    const auto shortRetestSignals =
        research::TrendPullbackBreakoutStrategy(retestConfig).generate(
            shortM15, shortH1, shortH4);
    if (shortRetestSignals[850].valid || !shortRetestSignals[851].valid ||
        shortRetestSignals[851].side != research::TradeSide::Short ||
        !shortRetestSignals[851].breakoutConfirmed ||
        !shortRetestSignals[851].pullbackDetected ||
        std::abs(shortRetestSignals[851].priorLow - shortBreakoutLevel) > 1e-9)
        return 4;

    std::cout<<"trend strategy tests passed\n";
    return 0;
}
