#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace research {

enum class RecursiveRegime : std::uint8_t {
    Unknown = 0,
    Up = 1,
    Down = 2,
    Range = 3
};

struct TransitionSample {
    // UTC milliseconds. Labels may overlap, but every label used for fitting
    // must have matured by the explicit training cutoff.
    std::int64_t decisionTimeMs = 0;
    std::int64_t labelAvailableAtMs = 0;
    // Most recent completed 4h state first; history[0] is the current 4h state.
    std::vector<RecursiveRegime> history;
    RecursiveRegime slowState = RecursiveRegime::Unknown; // latest completed 1d state
    int volatilityBucket = 0;
    RecursiveRegime nextState = RecursiveRegime::Unknown; // label at the configured forward horizon
};

struct TransitionPrediction {
    std::array<double, 3> probability{{1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0}};
    std::size_t selectedDepth = 0;
    std::size_t effectiveDepth = 0;
    std::size_t support = 0;
    double entropy = 1.0986122886681098;
    double confidence = 0.0;
    bool valid = false;
};

struct AdaptiveMemoryConfig {
    std::vector<std::size_t> candidateDepths{1, 2, 3, 6, 12};
    std::size_t minContextSupport = 20;
    double dirichletAlpha = 1.0;
    double validationFraction = 0.20;
    double logLossEpsilon = 1e-12;
};

class AdaptiveMemoryTransitionModel {
public:
    explicit AdaptiveMemoryTransitionModel(AdaptiveMemoryConfig config = {});

    // Samples must be chronological and each label must be fully mature
    // before the next sample's decision timestamp.
    bool fit(const std::vector<TransitionSample>& chronologicalTrainingSamples,
             std::int64_t trainingCutoffTimeMs);

    TransitionPrediction predict(const std::vector<RecursiveRegime>& recentHistory,
                                 RecursiveRegime slowState,
                                 int volatilityBucket) const;

    bool isFitted() const noexcept { return fitted_; }
    std::size_t selectedDepth() const noexcept { return selectedDepth_; }

private:
    using Counts = std::array<double, 3>;
    using Table = std::unordered_map<std::string, Counts>;

    AdaptiveMemoryConfig config_;
    std::vector<std::size_t> depths_;
    std::vector<Table> tables_;
    Counts globalCounts_{{0.0, 0.0, 0.0}};
    std::size_t selectedDepth_ = 0;
    bool fitted_ = false;

    static int classIndex(RecursiveRegime state) noexcept;
    static std::string makeKey(const TransitionSample& sample, std::size_t depth);
    static std::string makeKey(const std::vector<RecursiveRegime>& history,
                               RecursiveRegime slowState, int volatilityBucket,
                               std::size_t depth);
    void addSample(Table& table, Counts& global, const TransitionSample& sample,
                   std::size_t depth) const;
    TransitionPrediction fromCounts(const Counts& counts, std::size_t support,
                                    std::size_t effectiveDepth) const;
};

enum class CandidateSide : std::uint8_t { Flat = 0, Long = 1, Short = 2 };

struct BaselineCandidate {
    CandidateSide side = CandidateSide::Flat;
    double riskBudget = 1.0; // normalized multiplier of the frozen baseline risk
};

struct OverlayConfig {
    bool enabled = false; // fail-open until thresholds are trained and frozen
    double adverseVetoProbability = 1.0;
    double adverseReduceProbability = 1.0;
    double reducedRiskMultiplier = 0.5;
};

struct OverlayDecision {
    bool allow = true;
    double riskMultiplier = 1.0;
    const char* reason = "baseline_unchanged";
};

class RecursiveStateSignalOverlay {
public:
    explicit RecursiveStateSignalOverlay(OverlayConfig config = {});
    OverlayDecision apply(const BaselineCandidate& baseline,
                          const TransitionPrediction& prediction) const;

private:
    OverlayConfig config_;
};

} // namespace research
