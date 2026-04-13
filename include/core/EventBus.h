#pragma once
#include "Event.h"
#include <vector>
#include <functional>

class EventBus {
public:
    using Handler = std::function<void(const Event&)>;

    void subscribe(Handler handler);
    void publish(const Event& event);

private:
    std::vector<Handler> handlers;
};
