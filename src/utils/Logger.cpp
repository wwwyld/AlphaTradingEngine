#include "utils/Logger.h"
#include <fstream>

void Logger::onEvent(const Event& e)
{
    std::ofstream ofs("event_log.csv", std::ios::app);

    if (!ofs.is_open()) return;

    ofs << static_cast<int>(e.type) << ","
        << e.timestamp << ","
        << e.symbol << ","
        << e.action << ","
        << e.price << ","
        << e.qty << "\n";

    ofs.close();
}
