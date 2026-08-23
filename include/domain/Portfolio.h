#pragma once

#include <string>
#include <unordered_map>
#include "Position.h"

namespace alpha {

class Portfolio {
public:
    void updatePosition(const Position& position);

    const std::unordered_map<std::string, Position>& positions() const;

private:
    std::unordered_map<std::string, Position> positions_;
};

}
