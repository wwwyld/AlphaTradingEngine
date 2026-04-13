#include "core/EventBus.h"

void EventBus::subscribe(Handler handler) {
    handlers.push_back(handler);
}

void EventBus::publish(const Event& event) {
    for (auto& h : handlers) {
        h(event);
    }
}
