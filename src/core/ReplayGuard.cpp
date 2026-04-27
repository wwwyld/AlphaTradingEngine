#include "core/ReplayGuard.h"
#include <filesystem>
#include <fstream>

ReplayGuard::ReplayGuard(const std::string& stateFilePath)
    : stateFilePath(stateFilePath) {
    load();
}

void ReplayGuard::load() {
    std::ifstream ifs(stateFilePath);
    if (!ifs.is_open()) return;

    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty()) {
            seen.insert(line);
        }
    }
}

void ReplayGuard::append(const std::string& key) {
    const std::filesystem::path p(stateFilePath);
    if (!p.parent_path().empty()) {
        std::filesystem::create_directories(p.parent_path());
    }

    std::ofstream ofs(stateFilePath, std::ios::app);
    if (!ofs.is_open()) return;
    ofs << key << "\n";
}

bool ReplayGuard::shouldProcess(const std::string& key) {
    if (seen.find(key) != seen.end()) {
        return false;
    }
    seen.insert(key);
    append(key);
    return true;
}
