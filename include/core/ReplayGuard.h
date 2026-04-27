#pragma once
#include <string>
#include <unordered_set>

class ReplayGuard {
public:
    explicit ReplayGuard(const std::string& stateFilePath = "runtime/replay_guard.log");

    bool shouldProcess(const std::string& key);

private:
    void load();
    void append(const std::string& key);

    std::string stateFilePath;
    std::unordered_set<std::string> seen;
};
