#include "research/TradeEpisode.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace research {
namespace {
bool isTradeSide(const std::string& action, std::string& side) {
    if (action == "BUY" || action.rfind("BUY|", 0) == 0) { side = "BUY"; return true; }
    if (action == "SELL" || action.rfind("SELL|", 0) == 0) { side = "SELL"; return true; }
    return false;
}

bool isPositiveFinite(double value) {
    return std::isfinite(value) && value > 0.0;
}

struct Mark {
    long long epoch = 0;
    double price = 0.0;
    std::string timestamp;
};
}

bool TradeEpisodeBuilder::parseEpochSeconds(const std::string& value, long long& result) {
    if (value.empty()) return false;
    try {
        std::size_t consumed = 0;
        const auto parsed = std::stoll(value, &consumed);
        if (consumed != value.size() || parsed <= 0) return false;
        result = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

std::vector<TradeEpisode> TradeEpisodeBuilder::build(const std::vector<Event>& events) const {
    std::vector<TradeEpisode> episodes;
    std::unordered_map<std::string, std::size_t> episodeIndex;
    std::unordered_map<std::string, std::vector<Mark>> marketBySymbol;

    // Preserve journal order for lifecycle events; market marks are separately
    // indexed by symbol and timestamp for deterministic markout calculation.
    for (const auto& event : events) {
        if (event.type != EventType::MARKET || event.action != "TICK" ||
            event.symbol.empty() || !isPositiveFinite(event.price)) {
            continue;
        }
        long long epoch = 0;
        if (!parseEpochSeconds(event.timestamp, epoch)) continue;
        marketBySymbol[event.symbol].push_back({epoch, event.price, event.timestamp});
    }

    for (const auto& event : events) {
        if (event.type == EventType::SIGNAL) {
            std::string side;
            if (!isTradeSide(event.action, side) || event.correlationId.empty() ||
                event.symbol.empty() || !isPositiveFinite(event.price) ||
                !isPositiveFinite(event.qty)) {
                continue;
            }

            // One correlation ID must identify exactly one strategy decision.
            if (episodeIndex.find(event.correlationId) != episodeIndex.end()) {
                throw std::runtime_error("duplicate signal correlation id in event journal");
            }

            TradeEpisode episode;
            episode.correlationId = event.correlationId;
            episode.strategyId = event.strategyId;
            episode.strategyVersion = event.strategyVersion;
            episode.symbol = event.symbol;
            episode.side = side;
            episode.signalTimestamp = event.timestamp;
            episode.referencePrice = event.price;
            episode.requestedQty = event.qty;
            episodeIndex.emplace(episode.correlationId, episodes.size());
            episodes.push_back(std::move(episode));
            continue;
        }

        if (event.correlationId.empty()) continue;
        const auto found = episodeIndex.find(event.correlationId);
        if (found == episodeIndex.end()) continue;
        auto& episode = episodes[found->second];

        if (event.type == EventType::RISK) {
            if (event.action.find("|code=RISK_REJECT|") != std::string::npos ||
                event.action.rfind("RISK_REJECT", 0) == 0) {
                episode.riskRejected = true;
            }
            episode.findings.push_back("risk_decision_recorded: " + event.action);
        } else if (event.type == EventType::ORDER) {
            ++episode.orderEventCount;
            if (event.action.find("REJECTED") != std::string::npos ||
                event.action.find("REJECT") != std::string::npos) {
                episode.findings.push_back("order_rejected: " + event.action);
            }
        } else if (event.type == EventType::TRADE &&
                   (event.action.rfind("BUY|", 0) == 0 || event.action.rfind("SELL|", 0) == 0)) {
            if (event.symbol != episode.symbol || !isPositiveFinite(event.qty) ||
                !isPositiveFinite(event.price)) {
                episode.findings.push_back("invalid_fill_evidence_ignored");
                continue;
            }
            std::string fillSide = event.action.rfind("BUY|", 0) == 0 ? "BUY" : "SELL";
            if (fillSide != episode.side) {
                episode.findings.push_back("fill_side_mismatch");
                continue;
            }
            const double newQty = episode.filledQty + event.qty;
            episode.averageFillPrice = episode.filledQty == 0.0
                ? event.price
                : ((episode.averageFillPrice * episode.filledQty) + (event.price * event.qty)) / newQty;
            episode.filledQty = newQty;
            ++episode.fillEventCount;
            if (episode.firstFillTimestamp.empty()) episode.firstFillTimestamp = event.timestamp;
        }
    }

    for (auto& episode : episodes) {
        if (episode.riskRejected && episode.filledQty == 0.0) {
            episode.outcome = EpisodeOutcome::REJECTED;
            episode.findings.push_back("no_order_fill_after_risk_rejection");
            continue;
        }
        if (episode.filledQty <= 0.0) {
            episode.outcome = EpisodeOutcome::UNFILLED;
            episode.findings.push_back("signal_has_no_valid_fill_evidence");
            continue;
        }

        if (episode.filledQty > episode.requestedQty + 1e-9) {
            episode.findings.push_back("filled_quantity_exceeds_signal_quantity");
        }

        const double direction = episode.side == "BUY" ? 1.0 : -1.0;
        episode.estimatedSlippageCost =
            (episode.averageFillPrice - episode.referencePrice) * direction * episode.filledQty;

        long long fillEpoch = 0;
        const auto marks = marketBySymbol.find(episode.symbol);
        if (!parseEpochSeconds(episode.firstFillTimestamp, fillEpoch) || marks == marketBySymbol.end()) {
            episode.outcome = EpisodeOutcome::INSUFFICIENT_DATA;
            episode.findings.push_back("missing_valid_fill_timestamp_or_market_history");
            continue;
        }

        const Mark* latest = nullptr;
        for (const auto& mark : marks->second) {
            if (mark.epoch > fillEpoch && (latest == nullptr || mark.epoch > latest->epoch)) {
                latest = &mark;
            }
        }
        if (latest == nullptr) {
            episode.outcome = EpisodeOutcome::INSUFFICIENT_DATA;
            episode.findings.push_back("no_market_tick_after_fill_for_markout");
            continue;
        }

        episode.lastMarkTimestamp = latest->timestamp;
        episode.lastMarkPrice = latest->price;
        episode.markoutPnl = (latest->price - episode.averageFillPrice) *
                             direction * episode.filledQty;
        if (episode.markoutPnl > 1e-12) {
            episode.outcome = EpisodeOutcome::POSITIVE_MARKOUT;
            episode.findings.push_back("positive_markout_at_latest_recorded_market_tick");
        } else if (episode.markoutPnl < -1e-12) {
            episode.outcome = EpisodeOutcome::NEGATIVE_MARKOUT;
            episode.findings.push_back("negative_markout_at_latest_recorded_market_tick");
        } else {
            episode.outcome = EpisodeOutcome::FLAT_MARKOUT;
            episode.findings.push_back("approximately_flat_markout_at_latest_recorded_market_tick");
        }
        if (episode.estimatedSlippageCost > 1e-12) {
            episode.findings.push_back("estimated_adverse_execution_slippage");
        }
    }

    return episodes;
}

}
