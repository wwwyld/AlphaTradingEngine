#include "utils/Logger.h"
#include <fstream>

Logger::Logger(std::string filePath) : filePath(std::move(filePath)) {}

void Logger::onEvent(const Event& e)
{
    std::lock_guard<std::mutex> lock(mutex);
    std::ofstream ofs(filePath, std::ios::app);

    if (!ofs.is_open()) return;

    ofs << static_cast<int>(e.type) << ","
        << e.timestamp << ","
        << e.symbol << ","
        << e.action << ","
        << e.price << ","
        << e.qty << "\n";
}
