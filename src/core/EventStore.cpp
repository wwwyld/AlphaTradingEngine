#include "core/EventStore.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>
namespace {
int eventTypeToInt(EventType type) { return static_cast<int>(type); }
EventType eventTypeFromInt(int value) {
    if (value < static_cast<int>(EventType::MARKET) || value > static_cast<int>(EventType::DECISION))
        throw std::runtime_error("event journal contains unknown event type");
    return static_cast<EventType>(value);
}
void validateEvent(const Event& event) {
    if (event.eventId.empty() || event.correlationId.empty() || event.schemaVersion == 0)
        throw std::invalid_argument("event identity and schema version are required");
    if (!std::isfinite(event.price) || !std::isfinite(event.qty) ||
        !std::isfinite(event.fee) || event.fee < 0.0)
        throw std::invalid_argument("event numeric fields must be finite and fee nonnegative");
}
}
FileEventStore::FileEventStore(std::string filePath) : filePath_(std::move(filePath)) {
    if (filePath_.empty()) throw std::invalid_argument("event store file path must not be empty");
    const auto existing = readAllUnlocked();
    for (const auto& event : existing)
        if (!eventIds_.insert(event.eventId).second)
            throw std::runtime_error("duplicate event id in event journal");
}
void FileEventStore::append(const Event& event) {
    validateEvent(event);
    std::lock_guard<std::mutex> lock(mutex_);
    if (eventIds_.count(event.eventId) != 0) throw std::runtime_error("duplicate event id rejected");
    namespace fs = std::filesystem;
    const fs::path target(filePath_);
    if (target.has_parent_path()) fs::create_directories(target.parent_path());
    std::ofstream output(filePath_, std::ios::app);
    if (!output) throw std::runtime_error("cannot open event journal");
    output << "ALPHA_EVENT_V2 " << eventTypeToInt(event.type) << " " << event.schemaVersion << " "
           << std::quoted(event.eventId) << " " << std::quoted(event.correlationId) << " "
           << std::quoted(event.source) << " " << std::quoted(event.strategyId) << " "
           << std::quoted(event.strategyVersion) << " " << std::quoted(event.symbol) << " "
           << std::quoted(event.action) << " " << std::quoted(event.timestamp) << " "
           << std::setprecision(std::numeric_limits<double>::max_digits10)
           << event.price << " " << event.qty << " " << event.fee << "\n";
    output.flush();
    if (!output) throw std::runtime_error("cannot append event journal");
    eventIds_.insert(event.eventId);
}
std::vector<Event> FileEventStore::readAll() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return readAllUnlocked();
}
std::vector<Event> FileEventStore::readAllUnlocked() const {
    namespace fs = std::filesystem;
    if (!fs::exists(filePath_)) return {};
    std::ifstream input(filePath_);
    if (!input) throw std::runtime_error("cannot read event journal");
    std::vector<Event> events;
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty()) throw std::runtime_error("empty event journal record");
        std::istringstream record(line);
        std::string magic;
        int type = 0;
        unsigned int schemaVersion = 0;
        Event event;
        if (!(record >> magic >> type >> schemaVersion >>
              std::quoted(event.eventId) >> std::quoted(event.correlationId) >>
              std::quoted(event.source) >> std::quoted(event.strategyId) >>
              std::quoted(event.strategyVersion) >> std::quoted(event.symbol) >>
              std::quoted(event.action) >> std::quoted(event.timestamp) >>
              event.price >> event.qty))
            throw std::runtime_error("event journal is corrupt");
        if (magic == "ALPHA_EVENT_V2") {
            if (!(record >> event.fee)) throw std::runtime_error("event journal V2 record missing fee");
        } else if (magic != "ALPHA_EVENT_V1") {
            throw std::runtime_error("event journal record has unknown version");
        }
        std::string extra;
        if (record >> extra) throw std::runtime_error("event journal record has trailing data");
        event.type = eventTypeFromInt(type);
        event.schemaVersion = schemaVersion;
        validateEvent(event);
        events.push_back(std::move(event));
    }
    if (!input.eof()) throw std::runtime_error("event journal read failed");
    return events;
}
