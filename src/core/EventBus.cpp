#include "core/EventBus.h"

void EventBus::subscribe(Handler handler) {
    std::lock_guard<std::mutex> lock(mutex);
    handlers.push_back(std::move(handler));
}

void EventBus::publish(const Event& event) {
    std::vector<Handler> snapshot;
    {
        std::lock_guard<std::mutex> lock(mutex);
        snapshot = handlers;
    }

    for (auto& h : snapshot) {
        h(event);
    }
}
