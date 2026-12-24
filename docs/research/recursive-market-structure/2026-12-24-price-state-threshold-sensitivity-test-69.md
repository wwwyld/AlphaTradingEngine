# Round 69 — Price-state threshold sensitivity and transition-type decomposition

## Purpose

Round 68 corrected Round 67's control-selection defect by matching without replacement and enforcing non-overlapping control windows. Round 69 asks whether the event/control contrast survives alternative trailing-1h return thresholds and which transition types actually contribute.

This is an offline re-analysis of the exact 72-day source ZIPs embedded in the checksum-verified Round 68 GitHub Actions artifact (artifact 17740151956). It does not redownload or substitute observations. Three thresholds are tested: ±0.30%, ±0.50%, and ±0.75%. Timestamp offsets remain -5m, 0m, +5m.

## Method

- State is up when trailing 1h close return exceeds +threshold, down below -threshold, otherwise range.
- A transition requires the new state to persist for three bars and the prior state to have persisted for three bars.
- Event windows are separated by at least 13 bars.
- Controls are same-day stable windows in the event's prior state, matched by nearest trailing 1h realized volatility.
- Matching is greedy and without replacement; control centers are separated by at least 13 bars and cannot overlap any event window.
- The outcome is the absolute change in G over the pre-window (t-30m to t-5m) and post-window (t+5m to t+30m). Absolute change measures magnitude, not direction.
- For each date, the matched-event mean minus matched-control mean is calculated. Confidence intervals are percentile bootstrap intervals over dates (20,000 resamples; seed 20261224), not over individual 5m bars.

## Zero-offset results

| Trailing 1h state threshold | Confirmed events | Matched pairs | Match rate | Valid dates | Pre median daily difference (95% CI) | Post median daily difference (95% CI) |
|---|---:|---:|---:|---:|---:|---:|
| ±0.30% | 520 | 198 | 38.1% | 64 | -0.00048 [-0.00151, 0.00092] | +0.00263 [0.00062, 0.00533] |
| ±0.50% | 312 | 195 | 62.5% | 62 | +0.00218 [-0.00100, 0.00413] | +0.00872 [0.00630, 0.01427] |
| ±0.75% | 163 | 110 | 67.5% | 49 | +0.00430 [0.00017, 0.00849] | +0.01172 [0.00643, 0.01878] |

Positive post-window daily differences occurred on 42/64, 52/62, and 41/49 valid dates respectively. The pre-window result is weaker and more threshold-sensitive.

## Timestamp-offset sensitivity

Post-window median daily differences remained positive at every tested offset:

| Threshold | -5m | 0m | +5m |
|---|---:|---:|---:|
| ±0.30% | +0.00229 | +0.00263 | +0.00429 |
| ±0.50% | +0.00907 | +0.00872 | +0.00867 |
| ±0.75% | +0.01244 | +0.01172 | +0.01429 |

At ±0.30%, the post-window bootstrap interval excluded zero at all three offsets. At ±0.50% and ±0.75%, the same was true for the post-window median daily difference. Pre-window intervals generally included zero, except the zero-offset ±0.75% result; that exception did not persist at +5m.

## Transition-type decomposition

The matched sample is not balanced across transition types. At ±0.50%, the 195 matched pairs consist of:
- range→down: 88
- range→up: 95
- down→range: 7
- up→range: 5

Thus 93.8% of matched pairs are range→directional transitions. The strongest post-window contrast is concentrated in these two types:
- range→down: event-control post absolute-change difference about +0.01483
- range→up: about +0.01304

The trend→range groups are extremely small and show negative post contrasts in this sample; with only 12 matched pairs combined, this is exploratory and not a stable conclusion.

At ±0.30%, more trend→range events are matched (15 down→range, 23 up→range), and their post contrasts are negative, while range→directional contrasts are positive. At ±0.75%, only range→directional transitions obtain matched controls. This reveals an important selection issue: the overall post-transition effect is primarily evidence about range exits, not all possible market-state transitions.

## Matching diagnostics

At all thresholds and offsets:
- control reuse count = 0;
- overlapping selected-control window pairs = 0.

The match rate is only 38–68%, depending on threshold. Unmatched events are excluded from the paired comparison; therefore matching feasibility may select a non-representative subset. Volatility nearest-neighbor matching is not randomization and does not remove unobserved confounding.

## Interpretation

The most defensible statement is:

> In the sampled dates, after range→directional transitions, the magnitude of the account/position ratio-gap change over the following 25 minutes is generally larger than in same-day stable-range control windows matched on trailing realized volatility. This pattern persists across the tested price-state thresholds and timestamp offsets.

This does not show that the ratio gap predicts the transition: the measured post window begins after the transition. It does not establish causality, trader psychology, absolute exposure changes, or a trading edge. Metrics field semantics and earliest public availability remain incompletely certified. The gap G remains a relative ratio-composition statistic.

## Next research step

Round 70 should test whether the post-transition gap response is explained by the price move itself, volatility changes, or the transition type. Use matched controls with additional matching on pre-event absolute return and realized volatility, report matched/unmatched event characteristics, and retain range→up, range→down, up→range, and down→range as separate strata. Do not tune thresholds against a trading objective.
