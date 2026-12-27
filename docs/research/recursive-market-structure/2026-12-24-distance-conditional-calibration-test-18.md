# Round 18 — Distance-conditional probability calibration

Date: 2026-12-24  
Branch: `research/recursive-market-structure`  
Data: frozen round-09 H2/control daily risk panel  
Reproduction: `python tools/research/distance_calibration18.py`

## Question

Round 17 showed that global intercept and Platt calibration can improve some aggregate probability metrics, but distance-conditional errors remain: the model underestimates the 0–2% near-boundary risk and overestimates risk in the 2–10% bands. This round tests a distance-conditional correction learned from prior-year forward/OOF predictions.

## Method

- Keep event queues, fixed parent boundary, daily at-risk observations, and next-24h first-close-crossing label fixed.
- Generate calibration-year predictions quarter by quarter. For each quarter, train only on event starts before the quarter minus a 30-day purge; predict that quarter.
- Fit the final base model on all pre-test events with a 30-day purge.
- Estimate global logit intercept shift and distance-band-specific residual shifts from the prior year's OOF predictions.
- Shrink each distance-band residual shift toward the global shift by `n_events / (n_events + k)`, with k=10,20,40.
- Evaluate 2025 and 2026 forward-year test blocks. Bootstrap whole test events (500 replicates) for paired Brier and LogLoss differences against raw model.

## Results

| Test year | Model | Events | AUC | Brier | LogLoss | Observed mean | Predicted mean |
|---|---|---:|---:|---:|---:|---:|---:|
| 2025 | Raw | 62 | 0.9192 | 0.02869 | 0.11726 | 3.27% | 5.11% |
| 2025 | Global intercept | 62 | 0.9192 | 0.02878 | 0.11377 | 3.27% | 3.92% |
| 2025 | Distance shrink k=10 | 62 | 0.9302 | 0.02664 | 0.09715 | 3.27% | 5.21% |
| 2025 | Distance shrink k=20 | 62 | 0.9302 | 0.02624 | 0.09640 | 3.27% | 4.48% |
| 2025 | Distance shrink k=40 | 62 | 0.9301 | 0.02675 | 0.09841 | 3.27% | 3.94% |
| 2026 | Raw | 46 | 0.9312 | 0.01913 | 0.08238 | 2.11% | 3.79% |
| 2026 | Global intercept | 46 | 0.9312 | 0.01901 | 0.07887 | 2.11% | 2.90% |
| 2026 | Distance shrink k=10 | 46 | 0.9290 | 0.01885 | 0.07231 | 2.11% | 2.65% |
| 2026 | Distance shrink k=20 | 46 | 0.9290 | 0.01865 | 0.07183 | 2.11% | 2.55% |
| 2026 | Distance shrink k=40 | 46 | 0.9290 | 0.01856 | 0.07187 | 2.11% | 2.48% |

### Whole-event bootstrap: paired change vs raw model

Negative values favor the calibrated model.

| Year | k | ΔBrier mean | 95% interval | ΔLogLoss mean | 95% interval |
|---|---:|---:|---:|---:|---:|
| 2025 | 10 | -0.00214 | [-0.00516, 0.00025] | -0.02031 | [-0.02811, -0.01237] |
| 2025 | 20 | -0.00248 | [-0.00443, -0.00101] | -0.02085 | [-0.02721, -0.01550] |
| 2025 | 40 | -0.00196 | [-0.00278, -0.00123] | -0.01882 | [-0.02233, -0.01496] |
| 2026 | 10 | -0.00039 | [-0.00182, 0.00094] | -0.01040 | [-0.01722, -0.00321] |
| 2026 | 20 | -0.00047 | [-0.00162, 0.00066] | -0.01035 | [-0.01617, -0.00399] |
| 2026 | 40 | -0.00060 | [-0.00136, 0.00007] | -0.01071 | [-0.01544, -0.00566] |

### What changes by distance band?

For k=20:

| Year | Distance | Observed | Predicted |
|---|---|---:|---:|
| 2025 | 0–2% | 28.57% | 26.38% |
| 2025 | 2–5% | 5.16% | 9.94% |
| 2025 | 5–10% | 0.31% | 1.84% |
| 2026 | 0–2% | 17.65% | 22.57% |
| 2026 | 2–5% | 4.98% | 5.57% |
| 2026 | 5–10% | 0.34% | 0.49% |

The distance correction substantially improves the shape in 2025, but slightly overshoots the 0–2% band in 2026. Farther bands have zero observed positives in some cells; those finite-sample zeros must not be treated as a true zero hazard.

## Interpretation

1. Distance-conditional calibration improves aggregate LogLoss in both forward years, with whole-event bootstrap intervals below zero for all tested k values.
2. Brier improvement is more fragile: k=20/40 are convincing in 2025, but all 2026 intervals include zero.
3. AUC changes because the band-specific intercept shifts change ordering between rows in different bands. It is not a pure global recalibration.
4. The 2025 and 2026 near-band correction differs in magnitude. The correction is useful but not yet a stable probability lookup.
5. Calibration still depends on a small number of events (62 and 46 test events); repeated daily rows are not independent.

## Conclusion

A distance-conditional calibration layer is a stronger candidate than a single global intercept, especially for LogLoss. However, the correction magnitude and AUC effect are year-dependent. Do not select k from the test years or ship these values as fixed risk probabilities. Round 19 tests sensitivity to the number and placement of distance bands.

This is structural-risk calibration only, not a price-direction forecast or trading signal.
