#include "core/Engine.h"
#include "core/Event.h"

#include <string>
#include <vector>

int main()
{
    Engine engine("default", RunMode::LIVE_TRADE);
    std::vector<Event> events;
    engine.eventBus.subscribe([&](const Event& event) {
        events.push_back(event);
    });

    engine.run();

    if (events.size() != 1) return 1;
    if (events.front().type != EventType::RISK) return 2;
    if (events.front().symbol != "ENGINE") return 3;
    if (events.front().action.find("LIVE_TRADING_DISABLED") != 0) return 4;
    return 0;
}
