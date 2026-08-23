#include "organization/TaskScheduler.h"
#include <algorithm>

namespace organization {

bool TaskScheduler::submit(Task task)
{
    if (task.id.empty() || task.title.empty()) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    const auto duplicate = std::find_if(tasks_.begin(), tasks_.end(), [&](const Task& item) {
        return item.id == task.id;
    });
    if (duplicate != tasks_.end()) return false;
    tasks_.push_back(std::move(task));
    return true;
}

std::optional<Task> TaskScheduler::next()
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::max_element(tasks_.begin(), tasks_.end(), [](const Task& a, const Task& b) {
        const bool aPending = a.status == TaskStatus::PENDING;
        const bool bPending = b.status == TaskStatus::PENDING;
        if (aPending != bPending) return !aPending;
        return a.priority < b.priority;
    });
    if (it == tasks_.end() || it->status != TaskStatus::PENDING) return std::nullopt;
    it->status = TaskStatus::RUNNING;
    return *it;
}

bool TaskScheduler::complete(const std::string& taskId, TaskStatus status)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(tasks_.begin(), tasks_.end(), [&](const Task& task) {
        return task.id == taskId;
    });
    if (it == tasks_.end()) return false;
    it->status = status;
    return true;
}

std::vector<Task> TaskScheduler::snapshot() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return tasks_;
}

} // namespace organization
