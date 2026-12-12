#include "research/PostMortem.h"

#include <iomanip>
#include <sstream>

namespace research {

PostMortemReport PostMortemEngine::analyze(const std::vector<Event>& events) const {
    PostMortemReport report;
    report.episodes = TradeEpisodeBuilder{}.build(events);
    auto& summary = report.summary;
    summary.episodeCount = report.episodes.size();

    for (const auto& episode : report.episodes) {
        switch (episode.outcome) {
            case EpisodeOutcome::REJECTED: ++summary.rejectedCount; break;
            case EpisodeOutcome::UNFILLED: ++summary.unfilledCount; break;
            case EpisodeOutcome::INSUFFICIENT_DATA: ++summary.insufficientDataCount; break;
            case EpisodeOutcome::POSITIVE_MARKOUT:
                ++summary.positiveMarkoutCount;
                summary.totalMarkoutPnl += episode.markoutPnl;
                break;
            case EpisodeOutcome::NEGATIVE_MARKOUT:
                ++summary.negativeMarkoutCount;
                summary.totalMarkoutPnl += episode.markoutPnl;
                break;
            case EpisodeOutcome::FLAT_MARKOUT: ++summary.flatMarkoutCount; break;
        }
        summary.totalEstimatedSlippageCost += episode.estimatedSlippageCost;
    }
    return report;
}

std::string PostMortemReport::toText() const {
    std::ostringstream out;
    out << "ALPHA_TRADING_POST_MORTEM_V1\n"
        << "episodes=" << summary.episodeCount << "\n"
        << "rejected=" << summary.rejectedCount << "\n"
        << "unfilled=" << summary.unfilledCount << "\n"
        << "insufficient_data=" << summary.insufficientDataCount << "\n"
        << "positive_markout=" << summary.positiveMarkoutCount << "\n"
        << "negative_markout=" << summary.negativeMarkoutCount << "\n"
        << "flat_markout=" << summary.flatMarkoutCount << "\n"
        << std::setprecision(17)
        << "total_markout_pnl_estimate=" << summary.totalMarkoutPnl << "\n"
        << "total_adverse_slippage_cost_estimate=" << summary.totalEstimatedSlippageCost << "\n";

    for (const auto& episode : episodes) {
        out << "episode " << episode.correlationId
            << " symbol=" << episode.symbol
            << " side=" << episode.side
            << " strategy=" << episode.strategyId
            << " version=" << episode.strategyVersion
            << " outcome=" << static_cast<int>(episode.outcome)
            << " filled_qty=" << episode.filledQty
            << " avg_fill=" << episode.averageFillPrice
            << " mark=" << episode.lastMarkPrice
            << " markout_estimate=" << episode.markoutPnl
            << " slippage_estimate=" << episode.estimatedSlippageCost
            << "\n";
        for (const auto& finding : episode.findings) {
            out << "  finding: " << finding << "\n";
        }
    }
    return out.str();
}

}
