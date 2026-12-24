# Round 17 — Forward calibration transfer across calendar years

Date: 2026-12-24  
Branch: `research/recursive-market-structure`  
Data: frozen round-09 H2/control daily risk panel; BTCUSDT 1m trade OHLC  
Reproduction: `python tools/research/forward_calibration17.py --price-bars G40_price_bars_1m.csv --event-panel control_sample09_panel.csv --output-prefix forward_calibration17`

## Question

Can a calibration layer learned only from past out-of-sample daily-hazard predictions improve next-year probability quality? Does it preserve the risk ranking? Does a global calibration layer fix the distance-band errors found in round 16?

## Target and leakage controls

The target is a **daily at-risk observation**: whether the fixed parent boundary is first crossed by a 4h close during the next 24 hours. It is not the probability that an event will ever break its boundary.

- Keep the round-09 H2/control event queues, fixed parent boundaries, daily at-risk rows, and labels unchanged.
- Regime is classified using the previous completed UTC daily bar only.
- For each calibration year, generate calibration predictions quarter by quarter. Each quarter's base model is trained only on events starting at least 30 days before that quarter; the predictions are therefore forward/OOF, not in-sample fitted probabilities.
- Fit the final base model on all available pre-test events, with a 30-day event-start purge.
- Fit two calibration layers on prior-year OOF daily rows: (a) intercept-only prevalence correction, and (b) Platt logistic calibration on the base-model logit.
- Evaluate on the following calendar year. All reported primary metrics are daily-row metrics. Confidence intervals for metric changes resample whole event clusters, preserving within-event dependence.
- AUC is included as a ranking metric. Since both calibration maps are monotonic in this experiment, they should not materially change ranking.

## Samples

| Test year | Base-model training events | Prior-year OOF calibration events | Calibration rows | Test events | Test rows |
|---|---:|---:|---:|---:|---:|
| 2025 | 63 | 51 | 867 | 62 | 1,101 |
| 2026 | 126 | 62 | 1,101 | 46 | 947 |

The 2024 calibration OOF set has 51 events rather than the full 2024 event count because the earliest quarter does not have enough earlier event history to satisfy the 30-day-purged training rule.

## Forward-year results

| Test year | Calibration | AUC | Brier ↓ | LogLoss ↓ | Observed row rate | Mean predicted rate |
|---|---|---:|---:|---:|---:|---:|
| 2025 | Raw | 0.9192 | 0.02869 | 0.11726 | 3.27% | 5.11% |
| 2025 | Intercept only | 0.9192 | 0.02878 | 0.11377 | 3.27% | 3.92% |
| 2025 | Platt | 0.9192 | 0.02808 | 0.10911 | 3.27% | 4.09% |
| 2026 | Raw | 0.9312 | 0.01913 | 0.08238 | 2.11% | 3.79% |
| 2026 | Intercept only | 0.9312 | 0.01901 | 0.07887 | 2.11% | 2.90% |
| 2026 | Platt | 0.9312 | 0.01927 | 0.07091 | 2.11% | 3.19% |

The calibration layer leaves AUC unchanged, as expected. It improves LogLoss in both years. Platt improves Brier in 2025, but not in 2026. Intercept-only correction improves 2026 Brier by a very small amount and slightly worsens 2025 Brier.

## Event-cluster bootstrap of metric changes vs raw

Negative deltas mean the calibrated model has lower error than raw. 2,000 bootstrap resamples draw whole events, not individual daily rows.

| Test year | Calibration | Δ Brier mean | 95% CI | Δ LogLoss mean | 95% CI |
|---|---|---:|---:|---:|---:|
| 2025 | Intercept only | +0.000100 | [-0.000358, +0.000655] | -0.003413 | [-0.005921, -0.000492] |
| 2025 | Platt | -0.000616 | [-0.000855, -0.000378] | -0.008170 | [-0.009565, -0.006553] |
| 2026 | Intercept only | -0.000099 | [-0.000552, +0.000424] | -0.003409 | [-0.006033, -0.000431] |
| 2026 | Platt | +0.000093 | [-0.002815, +0.002978] | -0.011524 | [-0.020417, -0.001869] |

Interpretation:
- Platt gives a repeatable LogLoss improvement in these two forward years.
- Platt's Brier improvement is clear in 2025, but not in 2026.
- Intercept-only correction improves LogLoss, but its Brier changes are indistinguishable from zero under event-cluster bootstrap.
- No calibration layer improves AUC; calibration is not a ranking enhancement.

## The remaining problem: calibration still varies by distance

Observed vs predicted daily risk in selected distance bands:

| Test year | Calibration | 0–2% observed / predicted | 2–5% observed / predicted | 5–10% observed / predicted |
|---|---|---:|---:|---:|
| 2025 | Raw | 28.57 / 13.96% | 5.16 / 9.66% | 0.31 / 5.23% |
| 2025 | Intercept only | 28.57 / 10.87% | 5.16 / 7.43% | 0.31 / 3.98% |
| 2025 | Platt | 28.57 / 13.62% | 5.16 / 8.39% | 0.31 / 3.76% |
| 2026 | Raw | 17.65 / 14.31% | 4.98 / 8.47% | 0.34 / 3.28% |
| 2026 | Intercept only | 17.65 / 11.12% | 4.98 / 6.49% | 0.34 / 2.48% |
| 2026 | Platt | 17.65 / 32.66% | 4.98 / 6.34% | 0.34 / 0.26% |

The global calibrator cannot correct every distance band simultaneously. In 2025, all methods substantially understate the nearest band and overstate the 5–10% band. In 2026, Platt overshoots the nearest band. This is consistent with round 16: the distance response is nonlinear and its probability level shifts over time.

## Conclusion

1. A prior-year calibration layer can improve LogLoss without changing the underlying ranking.
2. Platt calibration has the strongest LogLoss result in both test years, but its Brier improvement does not transfer consistently.
3. A single global calibration map does not solve distance-conditional miscalibration. The near-boundary and middle-distance bands remain biased in different directions.
4. The sample is small at the event level (46–62 test events per year); these results are a research diagnostic, not a production calibration guarantee.
5. The current model is better described as a **risk ranker with a partially calibratable daily hazard score**, not a stable probability oracle.

## Next research step

Test a deliberately low-complexity **distance-conditional calibration** layer with shrinkage toward the global calibrator. Fit it only on prior-year forward/OOF predictions, require minimum event support per distance band, and compare it with the global Platt layer on the next year. Do not add more features or change the frozen event labels.
