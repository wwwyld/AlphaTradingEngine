#pragma once

#include "core/EngineStatusSnapshot.h"
#include <string>

namespace control {
std::string toSystemStatusJson(const EngineStatusSnapshot& snapshot);
}
