#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace market {

enum class TrendDirection { Unavailable, Neutral, Bullish, Bearish };
enum class FeatureStatus { Unavailable, WarmingUp, Ready };

// One immutable feature record derived only from a fully closed timeframe bar.
struct TimeframeFeatureSnapshot {
    std::string symbol;
    std::string timeframe;
    std::int64_t barOpenTimeMs = 0;
    std::int64_t barCloseTimeMs = 0;
    TrendDirection direction = TrendDirection::Unavailable;
    FeatureStatus status = FeatureStatus::Unavailable;
    double strength = 0.0;
    double volatility = 0.0;
    std::string reason;

    bool isValid() const {
        if (symbol.empty() || timeframe.empty() || barOpenTimeMs < 0 ||
            barCloseTimeMs < barOpenTimeMs ||
            !std::isfinite(strength) || !std::isfinite(volatility) ||
            strength < 0.0 || volatility < 0.0) return false;
        if (status == FeatureStatus::Ready &&
            direction == TrendDirection::Unavailable) return false;
        if (status != FeatureStatus::Ready &&
            direction != TrendDirection::Unavailable) return false;
        return true;
    }
};

struct SnapshotLookupResult {
    const TimeframeFeatureSnapshot* snapshot = nullptr;
    bool found = false;
};

// Snapshots must be chronological and belong to one symbol/timeframe.
// A snapshot is visible only when barCloseTimeMs is strictly before decisionTimeMs.
class TimeframeSnapshotSeries {
public:
    bool assign(std::vector<TimeframeFeatureSnapshot> snapshots) {
        if (snapshots.empty()) {
            snapshots_.clear();
            symbol_.clear();
            timeframe_.clear();
            return true;
        }
        const auto& first = snapshots.front();
        if (!first.isValid()) return false;
        for (std::size_t i = 0; i < snapshots.size(); ++i) {
            const auto& item = snapshots[i];
            if (!item.isValid() || item.symbol != first.symbol ||
                item.timeframe != first.timeframe ||
                (i && item.barOpenTimeMs <= snapshots[i - 1].barOpenTimeMs) ||
                (i && item.barCloseTimeMs <= snapshots[i - 1].barCloseTimeMs))
                return false;
        }
        symbol_ = first.symbol;
        timeframe_ = first.timeframe;
        snapshots_ = std::move(snapshots);
        return true;
    }

    SnapshotLookupResult latestClosedBefore(std::int64_t decisionTimeMs) const {
        SnapshotLookupResult result;
        for (const auto& item : snapshots_) {
            if (item.barCloseTimeMs < decisionTimeMs) {
                result.snapshot = &item;
                result.found = true;
            } else {
                break;
            }
        }
        return result;
    }

    const std::vector<TimeframeFeatureSnapshot>& snapshots() const {
        return snapshots_;
    }

private:
    std::string symbol_;
    std::string timeframe_;
    std::vector<TimeframeFeatureSnapshot> snapshots_;
};

} // namespace market
