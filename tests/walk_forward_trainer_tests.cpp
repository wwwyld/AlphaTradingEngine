#include "research/WalkForwardTrainer.h"
#include <iostream>
int main(){
 market::KlineSeries m,h1,h4;m.symbol=h1.symbol=h4.symbol="BTCUSDT";m.interval="15m";h1.interval="1h";h4.interval="4h";
 market::FundingRateSeries f;f.symbol="BTCUSDT";
 research::WalkForwardTrainerConfig cfg;cfg.trainBars=100;cfg.testBars=20;cfg.stepBars=20;cfg.minimumTrainTrades=1;
 const auto result=research::WalkForwardTrainer(cfg).run(m,h1,h4,f);
 if(result.valid||result.error.empty())return 1;
 std::cout<<"walk-forward trainer validation tests passed\n";return 0;
}
