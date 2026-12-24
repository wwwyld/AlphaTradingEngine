#include "research/AdaptiveMemoryTransitionModel.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace research {
namespace {
constexpr double kLog3 = 1.0986122886681098;

bool validState(RecursiveRegime state) {
    return state == RecursiveRegime::Up || state == RecursiveRegime::Down ||
           state == RecursiveRegime::Range;
}

double mean(const std::vector<double>& values) {
    if (values.empty()) return std::numeric_limits<double>::infinity();
    return std::accumulate(values.begin(), values.end(), 0.0) /
           static_cast<double>(values.size());
}

double standardError(const std::vector<double>& values) {
    if (values.size() < 2) return 0.0;
    const double m = mean(values);
    double sum = 0.0;
    for (double value : values) sum += (value - m) * (value - m);
    const double variance = sum / static_cast<double>(values.size() - 1);
    return std::sqrt(variance / static_cast<double>(values.size()));
}
}

AdaptiveMemoryTransitionModel::AdaptiveMemoryTransitionModel(AdaptiveMemoryConfig config)
    : config_(std::move(config)) {
    depths_ = config_.candidateDepths;
    depths_.erase(std::remove(depths_.begin(), depths_.end(), 0), depths_.end());
    std::sort(depths_.begin(), depths_.end());
    depths_.erase(std::unique(depths_.begin(), depths_.end()), depths_.end());
    if (depths_.empty()) depths_ = {1};
}

int AdaptiveMemoryTransitionModel::classIndex(RecursiveRegime state) noexcept {
    switch (state) {
    case RecursiveRegime::Up: return 0;
    case RecursiveRegime::Down: return 1;
    case RecursiveRegime::Range: return 2;
    default: return -1;
    }
}

std::string AdaptiveMemoryTransitionModel::makeKey(
    const TransitionSample& sample, std::size_t depth) {
    return makeKey(sample.history, sample.slowState, sample.volatilityBucket, depth);
}

std::string AdaptiveMemoryTransitionModel::makeKey(
    const std::vector<RecursiveRegime>& history, RecursiveRegime slowState,
    int volatilityBucket, std::size_t depth) {
    std::string key;
    key.reserve(depth + 24);
    key.push_back(static_cast<char>('0' + static_cast<int>(slowState)));
    key.push_back(':');
    key += std::to_string(volatilityBucket);
    key.push_back(':');
    for (std::size_t i = 0; i < depth; ++i) {
        key.push_back(static_cast<char>('0' + static_cast<int>(history[i])));
    }
    return key;
}

void AdaptiveMemoryTransitionModel::addSample(
    Table& table, Counts& global, const TransitionSample& sample,
    std::size_t depth) const {
    const int cls = classIndex(sample.nextState);
    if (cls < 0 || sample.history.size() < depth || !validState(sample.slowState)) return;
    auto& counts = table[makeKey(sample, depth)];
    counts[static_cast<std::size_t>(cls)] += 1.0;
    global[static_cast<std::size_t>(cls)] += 1.0;
}

TransitionPrediction AdaptiveMemoryTransitionModel::fromCounts(
    const Counts& counts, std::size_t support, std::size_t effectiveDepth) const {
    TransitionPrediction result;
    const double alpha = config_.dirichletAlpha;
    const double denominator = counts[0] + counts[1] + counts[2] + 3.0 * alpha;
    if (!(denominator > 0.0) || !std::isfinite(denominator)) return result;

    result.probability = {{(counts[0] + alpha) / denominator,
                           (counts[1] + alpha) / denominator,
                           (counts[2] + alpha) / denominator}};
    result.support = support;
    result.effectiveDepth = effectiveDepth;
    result.selectedDepth = selectedDepth_;
    result.entropy = 0.0;
    for (double p : result.probability) result.entropy -= p * std::log(p);
    result.confidence = std::clamp(1.0 - result.entropy / kLog3, 0.0, 1.0);
    result.valid = true;
    return result;
}

bool AdaptiveMemoryTransitionModel::fit(
    const std::vector<TransitionSample>& samples,
    std::int64_t trainingCutoffTimeMs) {
    fitted_ = false;
    selectedDepth_ = 0;
    tables_.clear();
    globalCounts_ = {{0.0, 0.0, 0.0}};

    const std::size_t maxDepth = depths_.back();
    if (samples.size() < maxDepth + 30 ||
        config_.minContextSupport == 0 ||
        !std::isfinite(config_.dirichletAlpha) || config_.dirichletAlpha <= 0.0 ||
        !std::isfinite(config_.validationFraction) ||
        config_.validationFraction <= 0.0 || config_.validationFraction >= 0.5 ||
        !std::isfinite(config_.logLossEpsilon) ||
        config_.logLossEpsilon <= 0.0 || config_.logLossEpsilon >= 0.1) return false;

    std::int64_t previousDecisionTime = -1;
    for (const auto& sample : samples) {
        if (sample.decisionTimeMs < 0 || sample.decisionTimeMs <= previousDecisionTime ||
            sample.labelAvailableAtMs < sample.decisionTimeMs ||
            sample.labelAvailableAtMs > trainingCutoffTimeMs ||
            sample.history.size() < maxDepth || !validState(sample.slowState) ||
            !validState(sample.nextState) ||
            !std::all_of(sample.history.begin(), sample.history.end(), validState)) return false;
        previousDecisionTime = sample.decisionTimeMs;
    }

    const std::size_t validationSize = std::max<std::size_t>(
        10, static_cast<std::size_t>(std::ceil(samples.size() * config_.validationFraction)));
    const std::size_t prefixSize = samples.size() - validationSize;
    if (prefixSize < maxDepth + config_.minContextSupport) return false;

    std::vector<double> candidateLoss(depths_.size(), std::numeric_limits<double>::infinity());
    std::vector<double> candidateSe(depths_.size(), 0.0);

    // Chronological prequential validation: predict a validation observation
    // from prior observations only, then reveal its label to the next step.
    for (std::size_t d = 0; d < depths_.size(); ++d) {
        const std::size_t depth = depths_[d];
        std::vector<Table> validationTables(depth + 1);
        Counts global{{0.0, 0.0, 0.0}};
        std::size_t revealed = 0;

        std::vector<double> losses;
        losses.reserve(validationSize);
        for (std::size_t i = prefixSize; i < samples.size(); ++i) {
            const auto& sample = samples[i];
            // Reveal only labels that were actually mature by this decision time.
            while (revealed < i && samples[revealed].labelAvailableAtMs <= sample.decisionTimeMs) {
                addSample(validationTables[depth], global, samples[revealed], depth);
                for (std::size_t shorter = 1; shorter < depth; ++shorter) {
                    Counts ignored{{0.0, 0.0, 0.0}};
                    addSample(validationTables[shorter], ignored, samples[revealed], shorter);
                }
                ++revealed;
            }
            const auto it = validationTables[depth].find(makeKey(sample, depth));
            Counts counts{{0.0, 0.0, 0.0}};
            std::size_t support = 0;
            if (it != validationTables[depth].end()) {
                counts = it->second;
                support = static_cast<std::size_t>(counts[0] + counts[1] + counts[2]);
            }
            if (support < config_.minContextSupport) {
                // Back off to a shorter history context, preserving the same
                // slow-state and volatility context.
                for (std::size_t shorter = depth; shorter > 1; --shorter) {
                    const auto backoffKey = makeKey(sample, shorter - 1);
                    const auto backoff = validationTables[shorter - 1].find(backoffKey);
                    if (backoff == validationTables[shorter - 1].end()) continue;
                    const auto& c = backoff->second;
                    const auto n = static_cast<std::size_t>(c[0] + c[1] + c[2]);
                    if (n >= config_.minContextSupport) {
                        counts = c;
                        support = n;
                        break;
                    }
                }
            }
            if (support < config_.minContextSupport) counts = global;
            const double denominator = counts[0] + counts[1] + counts[2] +
                                       3.0 * config_.dirichletAlpha;
            const int label = classIndex(sample.nextState);
            const double probability =
                (counts[static_cast<std::size_t>(label)] + config_.dirichletAlpha) /
                denominator;
            losses.push_back(-std::log(std::max(config_.logLossEpsilon, probability)));
            // The current label is not revealed until its availability time.
        }
        candidateLoss[d] = mean(losses);
        candidateSe[d] = standardError(losses);
    }

    const auto bestIt = std::min_element(candidateLoss.begin(), candidateLoss.end());
    const std::size_t bestIndex = static_cast<std::size_t>(bestIt - candidateLoss.begin());
    const double oneSeLimit = candidateLoss[bestIndex] + candidateSe[bestIndex];
    selectedDepth_ = depths_[bestIndex];
    for (std::size_t i = 0; i < depths_.size(); ++i) {
        if (candidateLoss[i] <= oneSeLimit) {
            selectedDepth_ = depths_[i]; // shortest context within one SE of best
            break;
        }
    }

    tables_.resize(selectedDepth_ + 1);
    globalCounts_ = {{0.0, 0.0, 0.0}};
    for (std::size_t i = 0; i < samples.size(); ++i) {
        if (samples[i].labelAvailableAtMs > trainingCutoffTimeMs) continue;
        addSample(tables_[selectedDepth_], globalCounts_, samples[i], selectedDepth_);
        // Store every shorter level for deterministic hierarchical backoff.
        for (std::size_t depth = 1; depth < selectedDepth_; ++depth) {
            Counts ignored{{0.0, 0.0, 0.0}};
            addSample(tables_[depth], ignored, samples[i], depth);
        }
    }
    fitted_ = true;
    return true;
}

TransitionPrediction AdaptiveMemoryTransitionModel::predict(
    const std::vector<RecursiveRegime>& history, RecursiveRegime slowState,
    int volatilityBucket) const {
    if (!fitted_ || history.size() < selectedDepth_ || !validState(slowState) ||
        !std::all_of(history.begin(), history.begin() + static_cast<std::ptrdiff_t>(selectedDepth_),
                     validState)) return {};

    for (std::size_t depth = selectedDepth_; depth > 0; --depth) {
        const auto& table = tables_[depth];
        const auto it = table.find(makeKey(history, slowState, volatilityBucket, depth));
        if (it == table.end()) continue;
        const auto& c = it->second;
        const auto support = static_cast<std::size_t>(c[0] + c[1] + c[2]);
        if (support >= config_.minContextSupport)
            return fromCounts(c, support, depth);
    }
    return fromCounts(globalCounts_, static_cast<std::size_t>(
        globalCounts_[0] + globalCounts_[1] + globalCounts_[2]), 0);
}

RecursiveStateSignalOverlay::RecursiveStateSignalOverlay(OverlayConfig config)
    : config_(config) {}

OverlayDecision RecursiveStateSignalOverlay::apply(
    const BaselineCandidate& baseline, const TransitionPrediction& prediction) const {
    OverlayDecision out;
    if (baseline.side == CandidateSide::Flat) {
        out.allow = false;
        out.riskMultiplier = 0.0;
        out.reason = "baseline_flat";
        return out;
    }
    if (!std::isfinite(baseline.riskBudget) || baseline.riskBudget < 0.0) {
        out.allow = false;
        out.riskMultiplier = 0.0;
        out.reason = "invalid_baseline_risk";
        return out;
    }
    if (!config_.enabled || !prediction.valid) return out;

    const double adverse = baseline.side == CandidateSide::Long
        ? prediction.probability[1] : prediction.probability[0];
    if (adverse >= config_.adverseVetoProbability) {
        out.allow = false;
        out.riskMultiplier = 0.0;
        out.reason = "recursive_adverse_state_veto";
    } else if (adverse >= config_.adverseReduceProbability) {
        out.riskMultiplier = std::clamp(config_.reducedRiskMultiplier, 0.0, 1.0);
        out.reason = "recursive_adverse_state_risk_reduction";
    }
    return out;
}

} // namespace research
