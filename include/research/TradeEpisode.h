#pragma once

#include "core/Event.h"

#include <cstddef>
#include <string>
#include <vector>

namespace research {

enum class EpisodeOutcome {
    REJECTED,
    UNFILLED,
    INSUFFICIENT_DATA,
    POSITIVE_MARKOUT,
    NEGATIVE_MARKOUT,
    FLAT_MARKOUT
};

struct TradeEpisode {
    std::string correlationId;
    std::string strategyId;
    std::string strategyVersion;
    std::string symbol;
    std::string side;
    std::string signalTimestamp;
    std::string firstFillTimestamp;
    std::string lastMarkTimestamp;

    double referencePrice = 0.0;
    double requestedQty = 0.0;
    double filledQty = 0.0;
    double averageFillPrice = 0.0;
    double lastMarkPrice = 0.0;

    // Mark-to-market estimate from the first fill to the latest later market
    // tick in the journal. This is not exchange-realized PnL.
    double markoutPnl = 0.0;

    // Positive means execution was worse than the signal reference price.
    double estimatedSlippageCost = 0.0;

    std::size_t orderEventCount = 0;
    std::size_t fillEventCount = 0;
    bool riskRejected = false;
    EpisodeOutcome outcome = EpisodeOutcome::INSUFFICIENT_DATA;
    std::vector<std::string> findings;
};

class TradeEpisodeBuilder {
public:
    std::vector<TradeEpisode> build(const std::vector<Event>& events) const;

private:
    static bool parseEpochSeconds(const std::string& value, long long& result);
};

}
