#include "core/EventBus.h"
#include "core/EventStore.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace {
int testAppendReplayAndDuplicateProtection() {
    const std::string path="test_events.journal";
    std::filesystem::remove(path);
    {
        FileEventStore store(path);
        Event event{EventType::TRADE,"BTCUSDT","BUY",100.5,0.25,"t1"};
        event.eventId="event-1"; event.correlationId="trade-1";
        event.source="test"; event.strategyId="funding"; event.strategyVersion="1.0";
        event.fee=0.0125;
        store.append(event);
        bool duplicateRejected=false;
        try { store.append(event); } catch(const std::runtime_error&) { duplicateRejected=true; }
        if(!duplicateRejected) return 1;
    }
    {
        FileEventStore recovered(path);
        const auto events=recovered.readAll();
        if(events.size()!=1) return 2;
        if(events[0].eventId!="event-1" || events[0].correlationId!="trade-1") return 3;
        if(events[0].strategyId!="funding" || events[0].strategyVersion!="1.0") return 4;
        if(events[0].price!=100.5 || events[0].qty!=0.25) return 5;
        if(events[0].fee!=0.0125 || events[0].schemaVersion!=2) return 6;
    }
    std::filesystem::remove(path);
    return 0;
}
int testEventBusAddsIdentity() {
    const std::string path="test_event_bus_store.journal";
    std::filesystem::remove(path);
    FileEventStore store(path);
    EventBus bus;
    Event observed;
    bus.setEventStore(&store);
    bus.subscribe([&](const Event& event){ observed=event; });
    Event event{EventType::MARKET,"ETHUSDT","TICK",2000.0,0.0,"t2"};
    bus.publish(event);
    if(observed.eventId.empty() || observed.correlationId.empty()) return 1;
    if(observed.schemaVersion!=2) return 2;
    const auto persisted=store.readAll();
    std::filesystem::remove(path);
    return persisted.size()==1 && persisted[0].eventId==observed.eventId ? 0 : 3;
}
int testLegacyV1JournalReplay() {
    const std::string path="test_events_v1.journal";
    {
        std::ofstream out(path,std::ios::trunc);
        out << "ALPHA_EVENT_V1 3 1 \"legacy-id\" \"legacy-corr\" \"legacy\" \"old-strategy\" \"1.0\" \"BTCUSDT\" \"BUY|id=7\" \"t0\" 100 0.1\n";
    }
    FileEventStore store(path);
    const auto events=store.readAll();
    std::filesystem::remove(path);
    return events.size()==1 && events[0].schemaVersion==1 && events[0].fee==0.0 ? 0 : 1;
}
int testFundingEventPersistence() {
    const std::string path="test_funding_events.journal";
    std::filesystem::remove(path);
    {
        FileEventStore store(path);
        EventBus bus;
        bus.setEventStore(&store);
        Event funding;
        funding.type=EventType::FUNDING;
        funding.symbol="BTCUSDT";
        funding.action="PAY|paidAt=1797033600000|next=1797062400000";
        funding.price=67000.0;
        funding.qty=0.01;
        funding.fee=0.0268;
        bus.publish(funding);
    }
    FileEventStore recovered(path);
    const auto events=recovered.readAll();
    std::filesystem::remove(path);
    return events.size()==1 && events[0].type==EventType::FUNDING &&
           events[0].fee==0.0268 && events[0].action.find("next=1797062400000")!=std::string::npos ? 0 : 1;
}

int testCorruptJournalRejected() {
    const std::string path="test_events_corrupt.journal";
    { std::ofstream out(path,std::ios::trunc); out << "broken-record\n"; }
    bool rejected=false;
    try { FileEventStore store(path); } catch(const std::runtime_error&) { rejected=true; }
    std::filesystem::remove(path);
    return rejected ? 0 : 1;
}
}
int main() {
    if(const int rc=testAppendReplayAndDuplicateProtection();rc!=0) {
        std::cerr<<"testAppendReplayAndDuplicateProtection failed: "<<rc<<"\n"; return rc;
    }
    if(const int rc=testEventBusAddsIdentity();rc!=0) {
        std::cerr<<"testEventBusAddsIdentity failed: "<<rc<<"\n"; return 20+rc;
    }
    if(const int rc=testFundingEventPersistence();rc!=0) {
        std::cerr<<"testFundingEventPersistence failed: "<<rc<<"\n"; return 28+rc;
    }
    if(const int rc=testLegacyV1JournalReplay();rc!=0) {
        std::cerr<<"testLegacyV1JournalReplay failed: "<<rc<<"\n"; return 25+rc;
    }
    if(const int rc=testCorruptJournalRejected();rc!=0) {
        std::cerr<<"testCorruptJournalRejected failed: "<<rc<<"\n"; return 30+rc;
    }
    std::cout<<"all event store tests passed\n";
    return 0;
}
