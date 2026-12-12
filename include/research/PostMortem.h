#pragma once

#include "research/TradeEpisode.h"

#include <cstddef>
#include <string>
#include <vector>

namespace research {

struct PostMortemSummary {
    std::size_t episodeCount = 0;
    std::size_t rejectedCount = 0;
    std::size_t unfilledCount = 0;
    std::size_t insufficientDataCount = 0;
    std::size_t positiveMarkoutCount = 0;
    std::size_t negativeMarkoutCount = 0;
    std::size_t flatMarkoutCount = 0;
    double totalMarkoutPnl = 0.0;
    double totalEstimatedSlippageCost = 0.0;
};

struct PostMortemReport {
    PostMortemSummary summary;
    std::vector<TradeEpisode> episodes;

    std::string toText() const;
};

class PostMortemEngine {
public:
    PostMortemReport analyze(const std::vector<Event>& events) const;
};

}
