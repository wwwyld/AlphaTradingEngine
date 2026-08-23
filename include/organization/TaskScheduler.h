#pragma once

#include "organization/Task.h"
#include <mutex>
#include <optional>
#include <vector>

namespace organization {

class TaskScheduler {
public:
    bool submit(Task task);
    std::optional<Task> next();
    bool complete(const std::string& taskId, TaskStatus status = TaskStatus::COMPLETED);
    std::vector<Task> snapshot() const;

private:
    mutable std::mutex mutex_;
    std::vector<Task> tasks_;
};

} // namespace organization
