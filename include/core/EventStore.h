#pragma once

#include "core/Event.h"

#include <mutex>
#include <set>
#include <string>
#include <vector>

class IEventStore {
public:
    virtual ~IEventStore() = default;
    virtual void append(const Event& event) = 0;
    virtual std::vector<Event> readAll() const = 0;
};

class FileEventStore final : public IEventStore {
public:
    explicit FileEventStore(std::string filePath);

    void append(const Event& event) override;
    std::vector<Event> readAll() const override;

private:
    std::vector<Event> readAllUnlocked() const;

    std::string filePath_;
    mutable std::mutex mutex_;
    std::set<std::string> eventIds_;
};
