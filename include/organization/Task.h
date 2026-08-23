#pragma once

#include <string>
#include <utility>

namespace organization {

enum class TaskStatus { PENDING, RUNNING, COMPLETED, FAILED, CANCELLED };

struct Task {
    std::string id;
    std::string title;
    std::string description;
    std::string assigneeId;
    TaskStatus status = TaskStatus::PENDING;
    int priority = 0;

    Task() = default;
    Task(std::string taskId, std::string taskTitle, int taskPriority = 0)
        : id(std::move(taskId)), title(std::move(taskTitle)), priority(taskPriority) {}
};

} // namespace organization
