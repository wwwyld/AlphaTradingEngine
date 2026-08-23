#pragma once

#include "BacktestEngine.h"

#include <cstddef>
#include <vector>

namespace research {

struct WalkForwardWindow {
    std::size_t trainStart = 0;
    std::size_t trainEnd = 0;
    std::size_t testStart = 0;
    std::size_t testEnd = 0;
};

struct WalkForwardResult {
    std::size_t windows = 0;
    BacktestResult aggregate;
    bool valid = false;
};

class WalkForwardEngine {
public:
    std::vector<WalkForwardWindow> windows(std::size_t observations,
                                           std::size_t trainSize,
                                           std::size_t testSize) const
    {
        std::vector<WalkForwardWindow> result;
        if (trainSize == 0 || testSize == 0 || observations < trainSize + testSize) return result;
        for (std::size_t testStart = trainSize; testStart + testSize <= observations; testStart += testSize) {
            result.push_back({testStart - trainSize, testStart, testStart, testStart + testSize});
        }
        return result;
    }

    WalkForwardResult evaluate(const std::vector<BacktestPoint>& points,
                               std::size_t trainSize,
                               std::size_t testSize) const
    {
        WalkForwardResult result;
        const auto ranges = windows(points.size(), trainSize, testSize);
        result.windows = ranges.size();
        if (ranges.empty()) return result;

        std::vector<BacktestPoint> outOfSample;
        for (const auto& range : ranges) {
            outOfSample.insert(outOfSample.end(),
                               points.begin() + static_cast<std::ptrdiff_t>(range.testStart),
                               points.begin() + static_cast<std::ptrdiff_t>(range.testEnd));
        }
        result.aggregate = BacktestEngine{}.run(outOfSample);
        result.valid = result.aggregate.valid;
        return result;
    }
};

} // namespace research
