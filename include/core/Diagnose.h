#pragma once
#include "core/RunMode.h"
#include "exchange/FuturesAPI.h"
#include <string>
#include <vector>

struct DiagnoseResult {
    std::string check;
    bool passed = false;
    std::string message;
};

class Diagnose {
public:
    static std::vector<DiagnoseResult> run(const FuturesAPI& api,
                                           const std::string& profile,
                                           RunMode mode,
                                           const std::string& listenKey = "");
};
