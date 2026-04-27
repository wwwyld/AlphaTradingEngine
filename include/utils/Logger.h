#pragma once
#include "core/Event.h"
#include <mutex>
#include <string>

class Logger {
public:
    explicit Logger(std::string filePath = "event_log.csv");
    void onEvent(const Event& e);

private:
    std::string filePath;
    std::mutex mutex;
};
