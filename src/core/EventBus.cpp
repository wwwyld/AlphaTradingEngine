#include "core/EventBus.h"

void EventBus::subscribe(Handler handler) {
    std::lock_guard<std::mutex> lock(mutex);
    handlers.push_back(std::move(handler));
}

void EventBus::publish(const Event& event) {
    Event enriched = event;
    if (enriched.eventId.empty()) enriched.eventId = makeEventId();
    if (enriched.correlationId.empty()) enriched.correlationId = enriched.eventId;

    std::vector<Handler> snapshot;
    {
        std::lock_guard<std::mutex> lock(mutex);
        snapshot = handlers;
    }

    for (auto& h : snapshot) {
        h(enriched);
    }
}
