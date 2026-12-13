#include "account/AccountEventHandler.h"
#include "account/AccountManager.h"
#include "account/AccountRecovery.h"
#include "account/FillEvent.h"
#include "core/EventBus.h"
#include "core/EventStore.h"
#include "core/PaperExecutionGateway.h"
#include "core/RiskManager.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
bool closeTo(double a,double b,double tolerance=1e-8) {
    return std::abs(a-b) <= tolerance;
}

int testRiskStatePersistsAndRollsDaily() {
    const std::string path="test_risk_state.dat";
    std::filesystem::remove(path);
    RiskConfig config;
    config.maxDailyLoss=2.0;
    config.maxConsecutiveLosses=2;
    config.maxOrdersPerMinute=20;
    const std::int64_t day=200*86400+100;
    Signal signal;
    signal.symbol="BTCUSDT";
    signal.action=SignalAction::BUY;
    signal.qty=0.001;

    {
        RiskManager risk(config,path);
        if(!risk.evaluate(signal,100.0,0.0,day).approved) return 1;
        risk.recordTradePnl(-1.1);
        if(risk.isHalted()) return 2;
    }
    {
        RiskManager recovered(config,path);
        if(!closeTo(recovered.dailyPnlSnapshot(),-1.1) ||
           recovered.consecutiveLossesSnapshot()!=1 || recovered.isHalted()) return 3;
        recovered.recordTradePnl(-1.1);
        if(!recovered.isHalted()) return 4;
    }
    {
        RiskManager recovered(config,path);
        if(!recovered.isHalted()) return 5;
        if(recovered.evaluate(signal,100.0,0.0,day).approved) return 6;
        if(!recovered.evaluate(signal,100.0,0.0,day+86400).approved) return 7;
        if(recovered.isHalted() || !closeTo(recovered.dailyPnlSnapshot(),0.0)) return 8;
    }
    std::filesystem::remove(path);
    return 0;
}

int testDailyRiskStateRebuiltFromJournal() {
    const std::string path="test_risk_rebuild_state.dat";
    std::filesystem::remove(path);
    RiskConfig config;
    config.maxDailyLoss=2.0;
    config.maxConsecutiveLosses=2;
    const std::int64_t day=300*86400+10;
    {
        RiskManager original(config,path);
        original.beginDailyReplay(day);
        original.recordTradePnl(-1.25);
        if(!closeTo(original.dailyPnlSnapshot(),-1.25)) return 1;
    }
    {
        RiskManager recovered(config,path);
        if(!closeTo(recovered.dailyPnlSnapshot(),-1.25)) return 2;
        recovered.beginDailyReplay(day+86400);
        if(!closeTo(recovered.dailyPnlSnapshot(),0.0) ||
           recovered.consecutiveLossesSnapshot()!=0 || recovered.isHalted()) return 3;
        recovered.recordTradePnl(-0.5);
    }
    {
        RiskManager recovered(config,path);
        if(!closeTo(recovered.dailyPnlSnapshot(),-0.5) ||
           recovered.consecutiveLossesSnapshot()!=1) return 4;
    }
    std::filesystem::remove(path);
    return 0;
}

int testFundingCashflowsDoNotCountAsConsecutiveTradeLosses() {
    RiskConfig config;
    config.maxDailyLoss=0.5;
    config.maxConsecutiveLosses=2;
    RiskManager risk(config);
    const std::int64_t day=400*86400+10;
    risk.beginDailyReplay(day);
    risk.recordTradePnl(-0.1);
    if(risk.consecutiveLossesSnapshot()!=1 || risk.isHalted()) return 1;
    risk.recordCashflowPnl(-0.15);
    risk.recordCashflowPnl(-0.15);
    if(!closeTo(risk.dailyPnlSnapshot(),-0.4) ||
       risk.consecutiveLossesSnapshot()!=1 || risk.isHalted()) return 2;
    risk.recordCashflowPnl(-0.11);
    if(!closeTo(risk.dailyPnlSnapshot(),-0.51) ||
       risk.consecutiveLossesSnapshot()!=1 || !risk.isHalted()) return 3;
    return 0;
}

int testCorruptRiskStateFailsClosed() {
    const std::string path="test_risk_state_corrupt.dat";
    { std::ofstream out(path,std::ios::trunc); out<<"broken-state\n"; }
    bool rejected=false;
    try { RiskManager risk(RiskConfig{},path); }
    catch(const std::runtime_error&) { rejected=true; }
    std::filesystem::remove(path);
    return rejected ? 0 : 1;
}

int testExecutionLedgerMismatchDetection() {
    const std::string executionPath="test_recovery_execution.csv";
    std::remove(executionPath.c_str());
    Execution execution(executionPath);
    Signal buy;
    buy.symbol="BTCUSDT"; buy.action=SignalAction::BUY; buy.qty=0.001; buy.stopPrice=66000.0;
    const auto submitted=execution.submitOrder(buy,"1797033600");
    const auto fill=execution.onFill(submitted.orderId,0.001,67000.0,"1797033601");
    account::AccountManager emptyLedger(100.0);
    if(account::executionPositionMatchesLedger(emptyLedger,execution,"BTCUSDT")) return 1;

    account::AccountManager restoredLedger(100.0);
    const auto fillEvent=account::toFillEvent(fill.tradeEvent);
    if(!fillEvent) return 2;
    restoredLedger.onFill(*fillEvent);
    if(!account::executionPositionMatchesLedger(restoredLedger,execution,"BTCUSDT")) return 3;

    account::AccountManager wrongAverageLedger(100.0);
    auto wrongAverageFill=*fillEvent;
    wrongAverageFill.price += 25.0;
    wrongAverageLedger.onFill(wrongAverageFill);
    if(account::executionPositionMatchesLedger(wrongAverageLedger,execution,"BTCUSDT")) return 6;
    if(!account::executionPositionHasProtectiveStop(execution)) return 5;

    const std::string emptyExecutionPath="test_recovery_empty_execution.csv";
    std::remove(emptyExecutionPath.c_str());
    Execution emptyExecution(emptyExecutionPath);
    if(account::executionPositionMatchesLedger(restoredLedger,emptyExecution,"BTCUSDT")) return 4;
    std::remove(executionPath.c_str());
    std::remove(emptyExecutionPath.c_str());
    return 0;
}

int testExecutionJournalCrashWindowsFailClosed() {
    const std::string pendingPath="test_crash_pending_execution.csv";
    std::remove(pendingPath.c_str());
    {
        Execution beforeCrash(pendingPath);
        Signal buy;
        buy.symbol="BTCUSDT"; buy.action=SignalAction::BUY;
        buy.qty=0.001; buy.stopPrice=66000.0;
        const auto submitted=beforeCrash.submitOrder(buy,"1797033600","crash-before-order-event");
        if(submitted.orderEvent.type!=EventType::ORDER) return 1;
    }
    {
        Execution recovered(pendingPath);
        if(account::executionHasNoPendingOrders(recovered)) return 2;
    }
    std::remove(pendingPath.c_str());

    const std::string filledPath="test_crash_filled_execution.csv";
    std::remove(filledPath.c_str());
    {
        Execution beforeCrash(filledPath);
        Signal buy;
        buy.symbol="BTCUSDT"; buy.action=SignalAction::BUY;
        buy.qty=0.001; buy.stopPrice=66000.0;
        const auto submitted=beforeCrash.submitOrder(buy,"1797033600","crash-before-fill-event");
        const auto filled=beforeCrash.onFill(submitted.orderId,0.001,67000.0,"1797033601");
        if(filled.tradeEvent.type!=EventType::TRADE) return 3;
    }
    {
        Execution recovered(filledPath);
        account::AccountManager emptyLedger(100.0);
        if(account::executionPositionMatchesLedger(emptyLedger,recovered,"BTCUSDT")) return 4;
        if(!account::executionPositionHasProtectiveStop(recovered)) return 5;
    }
    std::remove(filledPath.c_str());

    const std::string journalPath="test_crash_journal_only.journal";
    const std::string missingExecutionPath="test_crash_missing_execution.csv";
    std::remove(journalPath.c_str());
    std::remove(missingExecutionPath.c_str());
    {
        FileEventStore store(journalPath);
        EventBus bus;
        bus.setEventStore(&store);
        Event trade;
        trade.type=EventType::TRADE;
        trade.symbol="BTCUSDT";
        trade.action="BUY|id=77";
        trade.price=67000.0;
        trade.qty=0.001;
        trade.fee=0.0268;
        trade.timestamp="1797033601";
        bus.publish(trade);
    }
    {
        FileEventStore store(journalPath);
        account::AccountManager replayedLedger(100.0);
        EventBus replayBus;
        account::AccountEventHandler replayHandler(replayBus,replayedLedger);
        for(const auto& event:store.readAll()) replayHandler.onEvent(event);
        Execution missingExecution(missingExecutionPath);
        if(account::executionPositionMatchesLedger(replayedLedger,missingExecution,"BTCUSDT")) return 6;
    }
    std::remove(journalPath.c_str());
    std::remove(missingExecutionPath.c_str());
    return 0;
}

int testPaperRoundTripSoakAndJournalReplay() {
    const std::string executionPath="test_soak_execution.csv";
    const std::string journalPath="test_soak_events.journal";
    std::remove(executionPath.c_str());
    std::remove(journalPath.c_str());

    account::AccountManager liveLedger(100.0);
    Execution liveExecution(executionPath);
    FileEventStore liveStore(journalPath);
    EventBus bus;
    bus.setEventStore(&liveStore);
    account::AccountEventHandler liveHandler(bus,liveLedger);
    PaperExecutionGateway gateway(liveExecution,0.0004,2.0);

    constexpr int roundTrips=250;
    constexpr double quantity=0.0001;
    for(int i=0;i<roundTrips;++i) {
        const std::string timestamp=std::to_string(1797033600+i*2);
        Signal buy;
        buy.symbol="BTCUSDT"; buy.action=SignalAction::BUY; buy.qty=quantity; buy.stopPrice=66000.0;
        const auto buyOrder=gateway.submit(buy,timestamp,"soak-buy");
        const auto buyFill=gateway.fill(buyOrder.orderId,quantity,67000.0,timestamp);
        if(buyFill.tradeEvent.type!=EventType::TRADE || buyFill.feePaid<=0.0) return 1;
        bus.publish(buyFill.tradeEvent);

        Signal sell;
        sell.symbol="BTCUSDT"; sell.action=SignalAction::SELL; sell.qty=quantity; sell.stopPrice=68000.0;
        const auto sellOrder=gateway.submit(sell,timestamp,"soak-sell");
        const auto sellFill=gateway.fill(sellOrder.orderId,quantity,67020.0,timestamp);
        if(sellFill.tradeEvent.type!=EventType::TRADE || sellFill.feePaid<=0.0) return 2;
        bus.publish(sellFill.tradeEvent);
    }

    const auto persisted=liveStore.readAll();
    if(persisted.size()!=static_cast<std::size_t>(roundTrips*2)) return 3;
    if(std::abs(liveExecution.positionQty())>1e-10 ||
       std::abs(liveLedger.positions().get("BTCUSDT") ? liveLedger.positions().get("BTCUSDT")->quantity : 0.0)>1e-10)
        return 4;

    FileEventStore replayStore(journalPath);
    account::AccountManager replayLedger(100.0);
    EventBus replayBus;
    account::AccountEventHandler replayHandler(replayBus,replayLedger);
    for(const auto& event:replayStore.readAll()) replayHandler.onEvent(event);

    Execution replayedExecution(executionPath);
    if(!account::executionPositionMatchesLedger(replayLedger,replayedExecution,"BTCUSDT")) return 5;
    if(!closeTo(replayLedger.account().cash,liveLedger.account().cash,1e-7)) return 6;
    if(!closeTo(replayLedger.pnl().feesPaid,liveLedger.pnl().feesPaid,1e-7)) return 7;
    if(!closeTo(replayLedger.pnl().totalPnL(),liveLedger.pnl().totalPnL(),1e-7)) return 8;

    std::remove(executionPath.c_str());
    std::remove(journalPath.c_str());
    return 0;
}
}

int main() {
    if(const int rc=testRiskStatePersistsAndRollsDaily();rc!=0) {
        std::cerr<<"risk state persistence test failed: "<<rc<<"\n"; return rc;
    }
    if(const int rc=testDailyRiskStateRebuiltFromJournal();rc!=0) {
        std::cerr<<"daily risk journal rebuild test failed: "<<rc<<"\n"; return 5+rc;
    }
    if(const int rc=testFundingCashflowsDoNotCountAsConsecutiveTradeLosses();rc!=0) {
        std::cerr<<"funding cashflow loss-streak test failed: "<<rc<<"\n"; return 9+rc;
    }
    if(const int rc=testCorruptRiskStateFailsClosed();rc!=0) {
        std::cerr<<"corrupt risk state test failed: "<<rc<<"\n"; return 10+rc;
    }
    if(const int rc=testExecutionLedgerMismatchDetection();rc!=0) {
        std::cerr<<"execution/account reconciliation test failed: "<<rc<<"\n"; return 20+rc;
    }
    if(const int rc=testExecutionJournalCrashWindowsFailClosed();rc!=0) {\n        std::cerr<<"execution/event-journal crash-window test failed: "<<rc<<"\\n"; return 25+rc;\n    }\n    if(const int rc=testPaperRoundTripSoakAndJournalReplay();rc!=0) {
        std::cerr<<"paper soak/replay test failed: "<<rc<<"\n"; return 30+rc;
    }
    std::cout<<"paper soak and risk recovery tests passed\n";
    return 0;
}
