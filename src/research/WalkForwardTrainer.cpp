#include "research/WalkForwardTrainer.h"
#include <algorithm>
#include <cmath>
#include <limits>
namespace research {
namespace {
market::KlineSeries sliceCandles(const market::KlineSeries& source,std::size_t begin,std::size_t end) {
    market::KlineSeries out; out.symbol=source.symbol; out.interval=source.interval;
    out.candles.assign(source.candles.begin()+static_cast<std::ptrdiff_t>(begin),
                       source.candles.begin()+static_cast<std::ptrdiff_t>(end));
    return out;
}
std::vector<BacktestSignal> sliceSignals(const std::vector<BacktestSignal>& source,std::size_t begin,std::size_t end) {
    return {source.begin()+static_cast<std::ptrdiff_t>(begin),source.begin()+static_cast<std::ptrdiff_t>(end)};
}
market::FundingRateSeries sliceFunding(const market::FundingRateSeries& source,std::int64_t begin,std::int64_t end) {
    market::FundingRateSeries out; out.symbol=source.symbol;
    for(const auto& r:source.rates) if(r.fundingTimeMs>=begin&&r.fundingTimeMs<=end) out.rates.push_back(r);
    return out;
}
double score(const PortfolioBacktestResult& r,std::size_t minTrades) {
    if(!r.valid||r.trades<minTrades||r.totalReturn<=0.0||r.profitFactor<=1.0) return -std::numeric_limits<double>::infinity();
    const double pf=std::min(r.profitFactor,5.0);
    return 0.5*std::log(pf)+0.25*r.totalReturn-1.5*r.maxDrawdown;
}
}
WalkForwardTrainer::WalkForwardTrainer(WalkForwardTrainerConfig config):config_(config){}
WalkForwardTrainingResult WalkForwardTrainer::run(const market::KlineSeries& m15,
 const market::KlineSeries& h1,const market::KlineSeries& h4,
 const market::FundingRateSeries& funding,PortfolioBacktestConfig base) const {
 WalkForwardTrainingResult out; out.initialBalance=base.initialBalance; out.finalBalance=base.initialBalance;
 if(!m15.isValid()||!h1.isValid()||!h4.isValid()||m15.symbol!=h1.symbol||m15.symbol!=h4.symbol||
    (!funding.rates.empty()&&(!funding.isValid()||funding.symbol!=m15.symbol))||
    !config_.trainBars||!config_.testBars||!config_.stepBars||!config_.minimumTrainTrades) {
  out.error="invalid walk-forward input or configuration"; return out;
 }
 if(m15.candles.size()<config_.trainBars+config_.testBars){out.error="insufficient 15m history for one train/test fold";return out;}
 const std::size_t breakouts[]={12,20,32};
 const double stops[]={1.25,1.5,2.0};
 const double rewards[]={1.5,2.0,2.5};
 double equity=base.initialBalance, peak=equity;
 for(std::size_t trainStart=0;trainStart+config_.trainBars+config_.testBars<=m15.candles.size();trainStart+=config_.stepBars){
  const std::size_t trainEnd=trainStart+config_.trainBars,testStart=trainEnd;
  const std::size_t testEnd=testStart+config_.testBars;
  const auto trainBars=sliceCandles(m15,trainStart,trainEnd);
  const auto testBars=sliceCandles(m15,testStart,testEnd);
  const auto trainFunding=sliceFunding(funding,trainBars.candles.front().openTimeMs,trainBars.candles.back().closeTimeMs);
  const auto testFunding=sliceFunding(funding,testBars.candles.front().openTimeMs,testBars.candles.back().closeTimeMs);
  bool selected=false; WalkForwardFold fold; fold.trainStart=trainStart;fold.trainEnd=trainEnd;fold.testStart=testStart;fold.testEnd=testEnd;
  for(const auto breakout:breakouts) for(const auto stop:stops) for(const auto reward:rewards){
   TrendPullbackBreakoutConfig candidate;candidate.breakoutLookback=breakout;candidate.atrStopMultiplier=stop;candidate.rewardRisk=reward;
   const auto signals=TrendPullbackBreakoutStrategy(candidate).generate(m15,h1,h4);
   auto trainConfig=base;trainConfig.initialBalance=base.initialBalance;
   const auto trainResult=PortfolioBacktestEngine(trainConfig).run(trainBars,trainFunding,sliceSignals(signals,trainStart,trainEnd));
   const double candidateScore=score(trainResult,config_.minimumTrainTrades);
   if(candidateScore>fold.selectionScore||!selected){
    if(std::isfinite(candidateScore)){selected=true;fold.selected=candidate;fold.train=trainResult;fold.selectionScore=candidateScore;}
   }
  }
  if(!selected){out.error="no parameter candidate passed train filters in fold starting at bar "+std::to_string(trainStart);return out;}
  const auto testSignals=TrendPullbackBreakoutStrategy(fold.selected).generate(m15,h1,h4);
  auto testConfig=base;testConfig.initialBalance=equity;
  fold.test=PortfolioBacktestEngine(testConfig).run(testBars,testFunding,sliceSignals(testSignals,testStart,testEnd));
  if(!fold.test.valid){out.error="out-of-sample backtest failed";return out;}
  for(const double marked:fold.test.equityCurve){peak=std::max(peak,marked);if(peak>0.0)out.maxOutOfSampleDrawdown=std::max(out.maxOutOfSampleDrawdown,(peak-marked)/peak);}
  equity=fold.test.finalBalance;peak=std::max(peak,equity);
  out.outOfSampleTrades+=fold.test.trades;
  out.folds.push_back(fold);
 }
 if(out.folds.empty()){out.error="no complete walk-forward folds";return out;}
 out.finalBalance=equity;out.valid=true;return out;
}
}
