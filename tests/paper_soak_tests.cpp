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

int testBothExecutionJournalCrashWindowsFailClosed() {
    const std::string executionPath="test_crash_window_execution.csv";
    const std::string journalPath="test_crash_window_events.journal";
    const std::string emptyExecutionPath="test_crash_window_empty_execution.csv";
    std::filesystem::remove(executionPath);
    std::filesystem::remove(journalPath);
    std::filesystem::remove(emptyExecutionPath);

    Execution filledExecution(executionPath);
    Signal buy;
    buy.symbol="BTCUSDT";
    buy.action=SignalAction::BUY;
    buy.qty=0.1;
    buy.stopPrice=90.0;
    const auto submitted=filledExecution.submitOrder(buy,"1797033600");
    const auto fill=filledExecution.onFill(submitted.orderId,0.1,100.0,"1797033601");
    if(fill.tradeEvent.type!=EventType::TRADE) return 1;

    // Crash window A: execution state reached disk, but the trade event did not.
    FileEventStore emptyJournal(journalPath);
    account::AccountManager journalOnlyLedger(100.0);
    for(const auto& event:emptyJournal.readAll()) {
        const auto converted=account::toFillEvent(event);
        if(converted) journalOnlyLedger.onFill(*converted);
    }
    if(account::executionPositionMatchesLedger(journalOnlyLedger,filledExecution,"BTCUSDT"))
        return 2;

    // Crash window B: the trade event reached the journal, but execution state did not.
    Event trade=fill.tradeEvent;
    trade.eventId="crash-window-trade";
    trade.correlationId="crash-window-correlation";
    trade.source="paper-execution";
    FileEventStore committedJournal(journalPath);
    committedJournal.append(trade);
    Execution missingExecution(emptyExecutionPath);
    account::AccountManager eventOnlyLedger(100.0);
    for(const auto& event:committedJournal.readAll()) {
        const auto converted=account::toFillEvent(event);
        if(converted) eventOnlyLedger.onFill(*converted);
    }
    if(account::executionPositionMatchesLedger(eventOnlyLedger,missingExecution,"BTCUSDT"))
        return 3;

    std::filesystem::remove(executionPath);
    std::filesystem::remove(journalPath);
    std::filesystem::remove(emptyExecutionPath);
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
    if(const int rc=testCorruptRiskStateFailsClosed();rc!=0) {
        std::cerr<<"corrupt risk state test failed: "<<rc<<"\n"; return 10+rc;
    }
    if(const int rc=testExecutionLedgerMismatchDetection();rc!=0) {
        std::cerr<<"execution/account reconciliation test failed: "<<rc<<"\n"; return 20+rc;
    }
    if(const int rc=testBothExecutionJournalCrashWindowsFailClosed();rc!=0) {
        std::cerr<<"execution/journal crash-window recovery test failed: "<<rc<<"\\n"; return 25+rc;
    }
    if(const int rc=testPaperRoundTripSoakAndJournalReplay();rc!=0) {
        std::cerr<<"paper soak/replay test failed: "<<rc<<"\n"; return 30+rc;
    }
    std::cout<<"paper soak and risk recovery tests passed\n";
    return 0;
}
