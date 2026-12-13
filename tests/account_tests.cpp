#include "account/AccountEventHandler.h"
#include "account/AccountManager.h"
#include "account/FillEvent.h"
#include <cmath>
#include <iostream>
namespace {
bool closeTo(double a,double b){return std::abs(a-b)<1e-9;}
int testAccountFlow(){
    account::AccountManager manager(10000.0);
    account::FillEvent buy;
    buy.symbol="BTCUSDT"; buy.quantity=1.0; buy.price=5000.0; buy.isBuy=true;
    manager.onFill(buy);
    const auto* position=manager.positions().get("BTCUSDT");
    if(!position || !closeTo(position->quantity,1.0) || !closeTo(position->averagePrice,5000.0)) return 1;
    if(!closeTo(manager.account().cash,5000.0)) return 2;
    manager.markToMarket("BTCUSDT",5500.0);
    if(!closeTo(manager.pnl().unrealizedPnL,500.0)) return 3;
    if(!closeTo(manager.account().equity,10500.0)) return 4;
    return 0;
}
int testPartialCloseAndPositionReversalPnl(){
    account::AccountManager manager(10000.0);
    account::FillEvent buy;
    buy.symbol="BTCUSDT"; buy.quantity=1.0; buy.price=100.0; buy.isBuy=true;
    manager.onFill(buy);
    account::FillEvent partialSell=buy;
    partialSell.quantity=0.4; partialSell.price=110.0; partialSell.isBuy=false;
    manager.onFill(partialSell);
    if(!closeTo(manager.pnl().realizedPnL,4.0)) return 1;
    if(!closeTo(manager.positions().get("BTCUSDT")->quantity,0.6)) return 2;
    account::FillEvent reverseSell=buy;
    reverseSell.quantity=1.0; reverseSell.price=120.0; reverseSell.isBuy=false;
    manager.onFill(reverseSell);
    if(!closeTo(manager.pnl().realizedPnL,16.0)) return 3;
    if(!closeTo(manager.positions().get("BTCUSDT")->quantity,-0.4)) return 4;
    if(!closeTo(manager.positions().get("BTCUSDT")->averagePrice,120.0)) return 5;
    account::FillEvent reverseBuy=buy;
    reverseBuy.quantity=0.6; reverseBuy.price=100.0;
    manager.onFill(reverseBuy);
    if(!closeTo(manager.pnl().realizedPnL,24.0)) return 6;
    if(!closeTo(manager.positions().get("BTCUSDT")->quantity,0.2)) return 7;
    if(!closeTo(manager.positions().get("BTCUSDT")->averagePrice,100.0)) return 8;
    return 0;
}
int testFeesReduceCashAndNetPnl(){
    account::AccountManager manager(1000.0);
    account::FillEvent buy;
    buy.symbol="BTCUSDT"; buy.quantity=0.1; buy.price=100.0; buy.isBuy=true; buy.fee=0.04;
    manager.onFill(buy);
    if(!closeTo(manager.account().cash,989.96)) return 1;
    if(!closeTo(manager.account().equity,999.96)) return 2;
    if(!closeTo(manager.pnl().feesPaid,0.04)) return 3;
    if(!closeTo(manager.pnl().totalPnL(),-0.04)) return 4;
    return 0;
}
int testExecutionTradeEventDirections(){
    account::AccountManager manager(10000.0);
    EventBus bus;
    account::AccountEventHandler handler(bus,manager);
    Event buy;
    buy.type=EventType::TRADE; buy.symbol="ETHUSDT"; buy.action="BUY|id=42";
    buy.price=2000.0; buy.qty=2.0; buy.fee=0.2;
    bus.publish(buy);
    const auto* afterBuy=manager.positions().get("ETHUSDT");
    if(!afterBuy || !closeTo(afterBuy->quantity,2.0)) return 1;
    if(!closeTo(manager.account().cash,5999.8)) return 2;
    Event sell;
    sell.type=EventType::TRADE; sell.symbol="ETHUSDT"; sell.action="SELL|id=43";
    sell.price=2100.0; sell.qty=0.5;
    bus.publish(sell);
    const auto* afterSell=manager.positions().get("ETHUSDT");
    if(!afterSell || !closeTo(afterSell->quantity,1.5)) return 3;
    if(!closeTo(manager.account().cash,7049.8)) return 4;
    Event malformed=buy; malformed.action="NONE|id=44"; malformed.qty=1.0;
    bus.publish(malformed);
    if(!closeTo(manager.positions().get("ETHUSDT")->quantity,1.5)) return 5;
    Event fundingPay;
    fundingPay.type=EventType::FUNDING; fundingPay.symbol="ETHUSDT";
    fundingPay.action="PAY|paidAt=100|next=200"; fundingPay.fee=0.25;
    bus.publish(fundingPay);
    if(!closeTo(manager.account().cash,7049.55)) return 6;
    Event fundingReceive=fundingPay;
    fundingReceive.action="RECEIVE|paidAt=200|next=300"; fundingReceive.fee=0.10;
    bus.publish(fundingReceive);
    if(!closeTo(manager.account().cash,7049.65)) return 7;
    if(!closeTo(manager.pnl().fundingNet,-0.15)) return 8;
    if(!closeTo(manager.pnl().totalPnL(),199.65)) return 9;
    if(!closeTo(manager.account().equity,10199.65)) return 10;
    return 0;
}
}
int main(){
    if(const int rc=testAccountFlow();rc!=0){std::cerr<<"account flow test failed: "<<rc<<'\n';return rc;}
    if(const int rc=testFeesReduceCashAndNetPnl();rc!=0){std::cerr<<"fee accounting test failed: "<<rc<<'\n';return 10+rc;}
    if(const int rc=testExecutionTradeEventDirections();rc!=0){std::cerr<<"trade event direction test failed: "<<rc<<'\n';return 20+rc;}
    if(const int rc=testPartialCloseAndPositionReversalPnl();rc!=0){std::cerr<<"partial close/reversal pnl test failed: "<<rc<<'\n';return 30+rc;}
    std::cout<<"account tests passed\n";
    return 0;
}
