#include "core/EventBus.h"
#include "core/EventStore.h"

void EventBus::subscribe(Handler handler) {
    std::lock_guard<std::mutex> lock(mutex);
    handlers.push_back(std::move(handler));
}

void EventBus::setEventStore(IEventStore* store) {
    std::lock_guard<std::mutex> lock(mutex);
    eventStore = store;
}

void EventBus::publish(const Event& event) {
    Event enriched = event;
    if (enriched.eventId.empty()) enriched.eventId = makeEventId();
    if (enriched.correlationId.empty()) enriched.correlationId = enriched.eventId;

    std::vector<Handler> snapshot;
    IEventStore* store = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex);
        snapshot = handlers;
        store = eventStore;
    }

    // Persist before observers mutate account state or trigger downstream actions.
    if (store != nullptr) store->append(enriched);

    for (auto& h : snapshot) {
        h(enriched);
    }
}
