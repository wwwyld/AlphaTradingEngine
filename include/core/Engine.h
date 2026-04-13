#pragma once
#include "core/EventBus.h"

class Engine {
public:
    Engine();

    void run();

    EventBus eventBus;
};
