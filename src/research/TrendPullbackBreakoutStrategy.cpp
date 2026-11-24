#include "research/TrendPullbackBreakoutStrategy.h"
#include <algorithm>
#include <cmath>
#include <limits>
namespace research {
namespace {
std::vector<double> ema(const std::vector<market::Candle>& c, std::size_t n) {
    std::vector<double> v(c.size(), std::numeric_limits<double>::quiet_NaN());
    if (!n || c.size()<n) return v;
    const double a=2.0/(static_cast<double>(n)+1.0);
    double seed=0; for(std::size_t i=0;i<n;++i) seed+=c[i].close;
    v[n-1]=seed/static_cast<double>(n);
    for(std::size_t i=n;i<c.size();++i) v[i]=a*c[i].close+(1-a)*v[i-1];
    return v;
}
std::vector<double> atr(const std::vector<market::Candle>& c,std::size_t n) {
    std::vector<double> v(c.size(),std::numeric_limits<double>::quiet_NaN());
    if(!n||c.size()<=n) return v;
    std::vector<double> tr(c.size(),0);
    for(std::size_t i=1;i<c.size();++i) tr[i]=std::max({c[i].high-c[i].low,std::abs(c[i].high-c[i-1].close),std::abs(c[i].low-c[i-1].close)});
    double sum=0; for(std::size_t i=1;i<=n;++i) sum+=tr[i];
    v[n]=sum/static_cast<double>(n);
    for(std::size_t i=n+1;i<c.size();++i) v[i]=(v[i-1]*static_cast<double>(n-1)+tr[i])/static_cast<double>(n);
    return v;
}
}
TrendPullbackBreakoutStrategy::TrendPullbackBreakoutStrategy(TrendPullbackBreakoutConfig c):config_(c){}
std::vector<BacktestSignal> TrendPullbackBreakoutStrategy::generate(
 const market::KlineSeries& m15,const market::KlineSeries& h1,const market::KlineSeries& h4) const {
 std::vector<BacktestSignal> out(m15.candles.size());
 if(!m15.isValid()||!h1.isValid()||!h4.isValid()||m15.symbol!=h1.symbol||m15.symbol!=h4.symbol||
    !config_.h1FastEma||config_.h1SlowEma<=config_.h1FastEma||\n    !config_.h4FastEma||config_.h4SlowEma<=config_.h4FastEma||!config_.pullbackEma||
    !config_.atrPeriod||!config_.pullbackLookback||!config_.breakoutLookback||
    config_.atrStopMultiplier<=0||config_.rewardRisk<=0||config_.minAtrPercent<0) return out;
 const auto h1f=ema(h1.candles,config_.trendFastEma),h1s=ema(h1.candles,config_.trendSlowEma);
 const auto h4f=ema(h4.candles,config_.trendFastEma),h4s=ema(h4.candles,config_.trendSlowEma);
 const auto m15e=ema(m15.candles,config_.pullbackEma),m15a=atr(m15.candles,config_.atrPeriod);
 std::size_t p1=0,p4=0;
 for(std::size_t i=0;i<m15.candles.size();++i){
  const auto& b=m15.candles[i];
  while(p1+1<h1.candles.size()&&h1.candles[p1+1].closeTimeMs<=b.closeTimeMs)++p1;
  while(p4+1<h4.candles.size()&&h4.candles[p4+1].closeTimeMs<=b.closeTimeMs)++p4;
  if(h1.candles[p1].closeTimeMs>b.closeTimeMs||h4.candles[p4].closeTimeMs>b.closeTimeMs||
     !std::isfinite(h1f[p1])||!std::isfinite(h1s[p1])||!std::isfinite(h4f[p4])||
     !std::isfinite(h4s[p4])||!std::isfinite(m15e[i])||!std::isfinite(m15a[i])||
     i<config_.breakoutLookback||i<config_.pullbackLookback) continue;
  if(m15a[i]/b.close<config_.minAtrPercent) continue;
  double priorHigh=-std::numeric_limits<double>::infinity(),priorLow=std::numeric_limits<double>::infinity();
  for(std::size_t j=i-config_.breakoutLookback;j<i;++j){priorHigh=std::max(priorHigh,m15.candles[j].high);priorLow=std::min(priorLow,m15.candles[j].low);}
  bool lp=false,sp=false; double swingLow=std::numeric_limits<double>::infinity(),swingHigh=-swingLow;
  for(std::size_t j=i-config_.pullbackLookback;j<i;++j){
   lp=lp||(m15.candles[j].low<=m15e[j]&&m15.candles[j].close>=m15e[j]);
   sp=sp||(m15.candles[j].high>=m15e[j]&&m15.candles[j].close<=m15e[j]);
   swingLow=std::min(swingLow,m15.candles[j].low);swingHigh=std::max(swingHigh,m15.candles[j].high);
  }
  const bool bull=h1f[p1]>h1s[p1]&&h4f[p4]>h4s[p4],bear=h1f[p1]<h1s[p1]&&h4f[p4]<h4s[p4];
  if(bull&&lp&&b.close>priorHigh){double stop=std::min(swingLow,b.close-config_.atrStopMultiplier*m15a[i]);double risk=b.close-stop;if(risk>0)out[i]={TradeSide::Long,stop,b.close+config_.rewardRisk*risk,true};}
  else if(bear&&sp&&b.close<priorLow){double stop=std::max(swingHigh,b.close+config_.atrStopMultiplier*m15a[i]);double risk=stop-b.close;if(risk>0)out[i]={TradeSide::Short,stop,b.close-config_.rewardRisk*risk,true};}
 }
 return out;
}
}
