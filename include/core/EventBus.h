#pragma once
#include "Event.h"
#include <functional>
#include <mutex>
#include <vector>

class IEventStore;

class EventBus {
public:
    using Handler = std::function<void(const Event&)>;

    void subscribe(Handler handler);
    void publish(const Event& event);
    void setEventStore(IEventStore* store);

private:
    std::mutex mutex;
    std::vector<Handler> handlers;
    IEventStore* eventStore = nullptr;
};
