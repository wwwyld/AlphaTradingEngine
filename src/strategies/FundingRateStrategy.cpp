#include "strategies/FundingRateStrategy.h"
FundingRateStrategy::FundingRateStrategy(double triggerRate,double defaultQty,double momentumFilter)
 : triggerRate(triggerRate),defaultQty(defaultQty),momentumFilter(momentumFilter),lastPrice(0.0) {}
FundingRateStrategy::FundingRateStrategy(const FundingRateStrategyConfig& config)
 : FundingRateStrategy(config.triggerRate,config.defaultQty,config.momentumFilter) {}
std::optional<Signal> FundingRateStrategy::onMarketData(const MarketData& tick) {
 Signal s; s.symbol=tick.symbol; s.qty=defaultQty; s.confidence=0.5;
 if(tick.fundingRate < -triggerRate) { s.action=SignalAction::BUY; s.confidence=0.8; s.reason="negative funding mean reversion"; }
 else if(tick.fundingRate > triggerRate) { s.action=SignalAction::SELL; s.confidence=0.8; s.reason="positive funding carry short"; }
 else { s.action=SignalAction::HOLD; s.reason="funding in neutral range"; }
 if(lastPrice>0.0) {
  const double move=(tick.markPrice-lastPrice)/lastPrice;
  if((s.action==SignalAction::BUY && move < -momentumFilter) ||
     (s.action==SignalAction::SELL && move > momentumFilter)) {
   s.action=SignalAction::HOLD; s.confidence=0.2; s.reason="momentum filter veto";
  }
 }
 lastPrice=tick.markPrice; return s;
}
