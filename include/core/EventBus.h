#pragma once
#include "Event.h"
#include <functional>
#include <mutex>
#include <vector>

class EventBus {
public:
    using Handler = std::function<void(const Event&)>;

    void subscribe(Handler handler);
    void publish(const Event& event);

private:
    std::mutex mutex;
    std::vector<Handler> handlers;
};
