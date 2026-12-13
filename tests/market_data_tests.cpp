#include "core/CsvMarketDataSource.h"
#include "core/Engine.h"
#include <cstdio>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
class NeverStartSource final : public IMarketDataSource {
public:
 bool start() override { started=true; return true; }
 std::optional<MarketData> next() override { return std::nullopt; }
 std::string lastError() const override { return {}; }
 bool started=false;
};
int main() {
 const std::string path="test_market_data.csv";
 {
  std::ofstream out(path);
  out << "# fixture\n";
  out << "symbol,mark_price,funding_rate,timestamp\n";
  out << "ETHUSDT,2500.5,-0.0007,1797033600\n";
 }
 CsvMarketDataSource source(path);
 if(!source.start()) return 1;
 auto tick=source.next();
 if(!tick || tick->symbol!="ETHUSDT" || tick->markPrice!=2500.5 || tick->timestamp!="1797033600") return 2;
 if(source.next().has_value()) return 3;
 std::remove(path.c_str());

 auto never=std::make_unique<NeverStartSource>();
 auto* neverPtr=never.get();
 Engine engine("default",RunMode::LIVE_TRADE,std::move(never));
 if(std::abs(engine.accountSnapshot().cash-100.0)>1e-9 ||
    std::abs(engine.accountSnapshot().equity-100.0)>1e-9 ||
    std::abs(engine.accountSnapshot().available-100.0)>1e-9) return 4;
 int events=0;
 engine.eventBus.subscribe([&](const Event&) { ++events; });
 engine.run();
 if(neverPtr->started) return 5;
 if(events==0) return 6;
 std::cout << "market data, 100 USDT paper account and live fail-closed tests passed\n";
 return 0;
}
