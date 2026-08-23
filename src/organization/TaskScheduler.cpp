#include "organization/TaskScheduler.h"
#include <algorithm>
#include <utility>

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

    // Only PENDING tasks are candidates. Using max_element over the full
    // collection can accidentally select a completed/running task and then
    // return nullopt even when lower-priority pending work exists.
    auto it = tasks_.end();
    for (auto candidate = tasks_.begin(); candidate != tasks_.end(); ++candidate) {
        if (candidate->status != TaskStatus::PENDING) continue;
        if (it == tasks_.end() || candidate->priority > it->priority) {
            it = candidate;
        }
    }

    if (it == tasks_.end()) return std::nullopt;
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
