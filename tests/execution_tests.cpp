#include "core/Execution.h"
#include "core/PaperExecutionGateway.h"
#include "execution/OrderManager.h"
#include <cmath>
#include <cstdio>
#include <iostream>
#include <limits>
namespace {
int testOrderManagerTransitions(){
    execution::OrderManager manager;
    execution::Order order; order.id="test-1"; order.symbol="BTCUSDT"; order.quantity=1.0;
    if(!manager.create(order)) return 1;
    if(manager.create(order)) return 2;
    if(!manager.updateState(order.id,execution::OrderState::SUBMITTED)) return 3;
    if(!manager.updateState(order.id,execution::OrderState::ACCEPTED)) return 4;
    if(!manager.updateState(order.id,execution::OrderState::FILLED)) return 5;
    if(manager.updateState(order.id,execution::OrderState::CANCELLED)) return 6;
    return 0;
}
int testPaperExecutionCosts(){
    const std::string path="test_paper_costs_state.csv";
    std::remove(path.c_str());
    Execution execution(path);
    PaperExecutionGateway gateway(execution,0.001,10.0);
    Signal buy; buy.symbol="BTCUSDT"; buy.action=SignalAction::BUY; buy.qty=0.1;
    const auto submitted=gateway.submit(buy,"1797033600","paper-test");
    const auto fill=gateway.fill(submitted.orderId,0.1,100.0,"1797033601");
    std::remove(path.c_str());
    if(fill.tradeEvent.type!=EventType::TRADE) return 1;
    if(std::abs(fill.tradeEvent.price-100.1)>1e-9) return 2;
    if(std::abs(fill.feePaid-0.01001)>1e-9) return 3;
    if(std::abs(fill.tradeEvent.fee-0.01001)>1e-9) return 4;
    return 0;
}
int testProtectiveStopPersistenceAndTrigger() {
    const std::string path="test_execution_stop_state.csv";
    std::remove(path.c_str());
    {
        Execution execution(path);
        Signal buy;
        buy.symbol="BTCUSDT"; buy.action=SignalAction::BUY; buy.qty=0.1; buy.stopPrice=90.0;
        const auto submitted=execution.submitOrder(buy,"1797033600");
        const auto filled=execution.onFill(submitted.orderId,0.1,100.0,"1797033601");
        if(filled.tradeEvent.type!=EventType::TRADE) return 1;
        if(std::abs(execution.activeStopPrice()-90.0)>1e-9) return 2;
        if(!isProtectiveStopTriggered(execution.positionQty(),execution.activeStopPrice(),89.0)) return 3;
        if(isProtectiveStopTriggered(execution.positionQty(),execution.activeStopPrice(),91.0)) return 4;
    }
    {
        Execution recovered(path);
        if(std::abs(recovered.activeStopPrice()-90.0)>1e-9) return 5;
        Signal close;
        close.symbol="BTCUSDT"; close.action=SignalAction::SELL; close.qty=0.1;
        const auto submitted=recovered.submitOrder(close,"1797033602");
        const auto filled=recovered.onFill(submitted.orderId,0.1,88.0,"1797033603");
        if(filled.tradeEvent.type!=EventType::TRADE) return 6;
        if(std::abs(recovered.positionQty())>1e-12 || recovered.activeStopPrice()!=0.0) return 7;
        if(isProtectiveStopTriggered(recovered.positionQty(),recovered.activeStopPrice(),80.0)) return 8;
    }
    std::remove(path.c_str());
    if(!isProtectiveStopTriggered(-0.1,110.0,111.0)) return 9;
    if(isProtectiveStopTriggered(-0.1,110.0,109.0)) return 10;
    return 0;
}

int testRejectInvalidOrdersAndFills(){
    const std::string statePath="test_execution_validation_state.csv";
    std::remove(statePath.c_str());
    {
        Execution execution(statePath);
        Signal invalid; invalid.symbol="BTCUSDT"; invalid.action=SignalAction::BUY;
        invalid.qty=std::numeric_limits<double>::quiet_NaN();
        if(execution.submitOrder(invalid,"1797033600").orderEvent.type!=EventType::RISK) return 1;
        if(!execution.openOrders().empty()) return 2;
        invalid.qty=1.0; invalid.action=SignalAction::HOLD;
        if(execution.submitOrder(invalid,"1797033600").orderEvent.type!=EventType::RISK) return 3;
        if(!execution.openOrders().empty()) return 4;
        Signal valid; valid.symbol="BTCUSDT"; valid.action=SignalAction::BUY; valid.qty=1.0;
        const auto submitted=execution.submitOrder(valid,"1797033600");
        if(submitted.orderEvent.type!=EventType::ORDER || submitted.orderId<=0) return 5;
        const auto nanFill=execution.onFill(submitted.orderId,std::numeric_limits<double>::quiet_NaN(),100.0,"1797033601");
        if(nanFill.orderEvent.type!=EventType::RISK || execution.positionQty()!=0.0) return 6;
        const auto infinitePrice=execution.onFill(submitted.orderId,1.0,std::numeric_limits<double>::infinity(),"1797033601");
        if(infinitePrice.orderEvent.type!=EventType::RISK || execution.positionQty()!=0.0) return 7;
        if(execution.openOrders().size()!=1) return 8;
        const auto overfill=execution.onFill(submitted.orderId,1.1,100.0,"1797033601");
        if(overfill.orderEvent.type!=EventType::RISK || execution.positionQty()!=0.0) return 9;
        if(execution.openOrders().size()!=1) return 10;
        const auto filled=execution.onFill(submitted.orderId,1.0,100.0,"1797033602");
        if(filled.tradeEvent.type!=EventType::TRADE || execution.positionQty()!=1.0) return 11;
        if(!execution.openOrders().empty()) return 12;
    }
    std::remove(statePath.c_str());
    return 0;
}
}
int main(){
    const int stateResult=testOrderManagerTransitions();
    if(stateResult!=0){std::cerr<<"order manager test failed: "<<stateResult<<'\n';return stateResult;}
    const int stopResult=testProtectiveStopPersistenceAndTrigger();
    if(stopResult!=0){std::cerr<<"protective stop test failed: "<<stopResult<<std::endl;return 10+stopResult;}
    const int paperCostResult=testPaperExecutionCosts();
    if(paperCostResult!=0){std::cerr<<"paper execution cost test failed: "<<paperCostResult<<'\n';return 10+paperCostResult;}
    const int validationResult=testRejectInvalidOrdersAndFills();
    if(validationResult!=0){std::cerr<<"order validation test failed: "<<validationResult<<'\n';return 20+validationResult;}
    std::cout<<"execution tests passed\n";
    return 0;
}
