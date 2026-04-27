#pragma once

#include <optional>
#include <regex>
#include <string>

namespace SimpleJson {

inline std::optional<long long> extractInt64(const std::string& jsonText, const std::string& key) {
    const std::regex pattern("\\\"" + key + "\\\"\\s*:\\s*(-?\\d+)");
    std::smatch match;
    if (std::regex_search(jsonText, match, pattern) && match.size() > 1) {
        return std::stoll(match[1].str());
    }
    return std::nullopt;
}

inline std::optional<double> extractDouble(const std::string& jsonText, const std::string& key) {
    const std::regex pattern("\\\"" + key + "\\\"\\s*:\\s*(-?\\d+(?:\\.\\d+)?)");
    std::smatch match;
    if (std::regex_search(jsonText, match, pattern) && match.size() > 1) {
        return std::stod(match[1].str());
    }
    return std::nullopt;
}

inline std::optional<std::string> extractString(const std::string& jsonText, const std::string& key) {
    const std::regex pattern("\\\"" + key + "\\\"\\s*:\\s*\\\"([^\\\"]*)\\\"");
    std::smatch match;
    if (std::regex_search(jsonText, match, pattern) && match.size() > 1) {
        return match[1].str();
    }
    return std::nullopt;
}

inline bool hasKey(const std::string& jsonText, const std::string& key) {
    const std::regex pattern("\\\"" + key + "\\\"\\s*:");
    return std::regex_search(jsonText, pattern);
}

} // namespace SimpleJson
