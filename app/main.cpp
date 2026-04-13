#include "core/Engine.h"
#include "utils/Logger.h"

int main()
{
    Engine engine;
    Logger logger;

    engine.eventBus.subscribe([&](const Event& e) {
        logger.onEvent(e);
    });

    engine.run();

    return 0;
}
