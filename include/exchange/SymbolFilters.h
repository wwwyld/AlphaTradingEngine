#pragma once

#include "utils/SimpleJson.h"

#include <cmath>
#include <regex>
#include <string>

namespace exchange {

struct SymbolFilters {
    double quantityStep = 0.0;
    double minQuantity = 0.0;

    bool isValid() const {
        return std::isfinite(quantityStep) && std::isfinite(minQuantity) &&
               quantityStep > 0.0 && minQuantity > 0.0;
    }
};

inline SymbolFilters parseSymbolFilters(const std::string& exchangeInfo,
                                        const std::string& symbol) {
    SymbolFilters result;
    if (exchangeInfo.empty() || symbol.empty()) return result;

    const std::regex symbolPattern(
        "\"symbol\"\\s*:\\s*\"" + symbol + "\"");
    std::smatch symbolMatch;
    if (!std::regex_search(exchangeInfo, symbolMatch, symbolPattern)) return result;
    const auto symbolPosition = static_cast<std::size_t>(symbolMatch.position());
    const auto objectStart = exchangeInfo.rfind('{', symbolPosition);
    if (objectStart == std::string::npos) return result;

    bool inString = false;
    bool escaped = false;
    int depth = 0;
    std::size_t objectEnd = std::string::npos;
    for (std::size_t i = objectStart; i < exchangeInfo.size(); ++i) {
        const char ch = exchangeInfo[i];
        if (inString) {
            if (escaped) escaped = false;
            else if (ch == '\\') escaped = true;
            else if (ch == '"') inString = false;
            continue;
        }
        if (ch == '"') inString = true;
        else if (ch == '{') ++depth;
        else if (ch == '}' && --depth == 0) { objectEnd = i; break; }
    }
    if (objectEnd == std::string::npos) return result;

    const std::string symbolObject = exchangeInfo.substr(objectStart, objectEnd - objectStart + 1);
    const std::regex lotPattern("\"filterType\"\\s*:\\s*\"LOT_SIZE\"");
    std::smatch lotMatch;
    if (!std::regex_search(symbolObject, lotMatch, lotPattern)) return result;
    const auto lotPosition = static_cast<std::size_t>(lotMatch.position());
    const auto lotStart = symbolObject.rfind('{', lotPosition);
    if (lotStart == std::string::npos) return result;

    int lotDepth = 0;
    inString = false;
    escaped = false;
    std::size_t lotEnd = std::string::npos;
    for (std::size_t i = lotStart; i < symbolObject.size(); ++i) {
        const char ch = symbolObject[i];
        if (inString) {
            if (escaped) escaped = false;
            else if (ch == '\\') escaped = true;
            else if (ch == '"') inString = false;
            continue;
        }
        if (ch == '"') inString = true;
        else if (ch == '{') ++lotDepth;
        else if (ch == '}' && --lotDepth == 0) { lotEnd = i; break; }
    }
    if (lotEnd == std::string::npos) return result;

    const std::string lotObject = symbolObject.substr(lotStart, lotEnd - lotStart + 1);
    const auto step = SimpleJson::extractString(lotObject, "stepSize");
    const auto minimum = SimpleJson::extractString(lotObject, "minQty");
    if (!step || !minimum) return result;
    try {
        result.quantityStep = std::stod(*step);
        result.minQuantity = std::stod(*minimum);
    } catch (...) {
        return SymbolFilters{};
    }
    if (!result.isValid()) return SymbolFilters{};
    return result;
}

} // namespace exchange
