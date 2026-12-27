# Round 13 — Price-distance × volatility response surface

Date: 2026-12-24  
Branch: `research/recursive-market-structure`  
Data: `G40_price_bars_1m.csv`, BTCUSDT trade OHLC, 2023-12-01 through 2026-11-30 UTC  
Reproduction: `python tools/research/response_surface13.py --price-bars G40_price_bars_1m.csv --event-panel control_sample09_panel.csv --output-prefix response_surface13`

## Question

Does the next-24-hour first close-crossing risk depend jointly on (1) percentage distance from the fixed parent boundary and (2) current 4h Wilder ATR percentage? Is there a stable interaction beyond distance, event age, direction, cohort, and lagged market regime?

This is a structural-risk study, not a directional forecast or trading signal.

## Frozen definitions and leakage controls

- Reuse the round-09 H2 and ordinary-timepoint control cohorts and their fixed parent boundaries. Do not mix or redefine the event queues.
- At each daily landmark that remains at risk, `dist` is the current percentage distance from the fixed parent boundary; `atrp` is 4h Wilder ATR(14) divided by current 4h close.
- Label `y=1` only when the fixed parent boundary is first crossed by a 4h close during the next 24 hours. Each event contributes daily at-risk rows only until its first crossing.
- Market regime is classified from the **previous completed UTC daily bar** using EMA200 and its 30-day slope. The same day's final close is never used to classify an intraday observation.
- All train/test splits are chronological, with a 30-day event-start purge. Spline transforms and scalers are fitted on each training fold only.
- Risk rows within an event are dependent. Cell confidence intervals resample whole events, not individual rows.

## Panel

- 3,309 daily risk rows
- 180 event clusters: 90 H2 and 90 control
- 98 positive event clusters (53 H2, 45 control)
- 98 positive daily rows, because each event stops contributing after its first crossing

## Main response surface: interpretable fixed distance bands

Rates below are positive next-24h risk rows divided by at-risk rows. Event-cluster bootstrap 95% intervals are shown.

| Distance to parent boundary | Risk rows | Events | Positive events | Risk rate | Cluster 95% CI |
|---|---:|---:|---:|---:|---:|
| 0–2% | 168 | 85 | 51 | 30.36% | 23.93–37.86% |
| 2–5% | 578 | 118 | 40 | 6.92% | 5.05–9.12% |
| 5–10% | 900 | 133 | 7 | 0.78% | 0.29–1.43% |
| 10–20% | 1,147 | 98 | 0 | 0% | 0–0% |
| 20–100% | 516 | 46 | 0 | 0% | 0–0% |

The strongest and most stable gradient is distance: the 0–2% band has about 4.4 times the observed row risk of the 2–5% band, and the 2–5% band has about 8.9 times that of 5–10%. Zero observed events in farther bands is a statement about this finite panel and horizon, not proof of zero future risk.

### H2 vs control replication

| Cohort | Distance | Rows | Events | Positive events | Risk rate |
|---|---|---:|---:|---:|---:|
| H2 | 0–2% | 86 | 46 | 28 | 32.56% |
| Control | 0–2% | 82 | 39 | 23 | 28.05% |
| H2 | 2–5% | 269 | 59 | 22 | 8.18% |
| Control | 2–5% | 309 | 59 | 18 | 5.83% |
| H2 | 5–10% | 408 | 62 | 3 | 0.74% |
| Control | 5–10% | 492 | 71 | 4 | 0.81% |

Both cohorts show a similar distance gradient. This is consistent with round 09/10: the distance-to-boundary risk gradient is not unique to the H2 selection rule.

### Does ATR add a monotonic gradient inside the near-boundary zone?

For all cohorts combined, within distance 0–2%:

| 4h ATR% | Rows | Events | Positive events | Risk rate | Cluster 95% CI |
|---|---:|---:|---:|---:|---:|
| 0.75–1.00% | 71 | 44 | 23 | 32.39% | 24.00–41.43% |
| 1.00–1.25% | 34 | 27 | 10 | 29.41% | 15.15–46.67% |
| 1.25–1.50% | 18 | 15 | 9 | 50.00% | 26.32–75.00% |
| 1.50–2.00% | 18 | 17 | 5 | 27.78% | 5.88–52.94% |

The near-boundary subset hints that volatility may matter, but it does **not** show a clean monotonic dose-response. The highest-ATR cells are very small (the 2–3% ATR cell has only four rows/four events in the combined panel), so its rate is not interpretable. H2 and control show broadly similar shapes, but their cell-level uncertainty is wide.

## Strict time-out-of-sample model comparison

All models include direction, cohort, lagged regime, and event age. The feature sets are:
1. baseline: raw percentage distance + event age + controls;
2. ATR main effect: distance + ATR% + event age + controls;
3. interaction: standardized distance × standardized ATR% + both main effects + event age + controls;
4. spline interaction: training-fold splines for distance and ATR%, their interaction, event age, and controls.

Three chronological test folds:

| Test fold | Test events | Baseline AUC | +ATR AUC | Interaction AUC | Spline interaction AUC |
|---|---:|---:|---:|---:|---:|
| 2025-07 to 2025-09 | 15 | 0.9013 | 0.9007 | 0.9018 | 0.9030 |
| 2026-01 to 2026-03 | 13 | 0.9522 | 0.9547 | 0.9596 | 0.9461 |
| 2026-07 to 2026-09 | 17 | 0.8731 | 0.8704 | 0.8628 | 0.8561 |
| **Macro average** | **45 fold-event appearances** | **0.9089** | **0.9086** | **0.9081** | **0.9017** |

Macro-average Brier / LogLoss:

| Model | Brier (lower better) | LogLoss (lower better) |
|---|---:|---:|
| Baseline | 0.04056 | 0.14791 |
| + ATR main effect | 0.04051 | 0.14804 |
| Distance × ATR interaction | 0.04011 | 0.14640 |
| Spline interaction | 0.03761 | 0.13060 |

Interpretation:
- Adding ATR or an interaction does not improve AUC consistently. The interaction AUC delta vs baseline is +0.0006, +0.0074, then -0.0103 across the three folds.
- Interaction improves Brier and LogLoss in the first two folds but worsens both in the last fold.
- Spline interaction has the best macro Brier/LogLoss, but its AUC is lower on average and its third-fold metrics deteriorate. With only 13–17 test events per fold, this is not enough evidence to claim a stable nonlinear interaction; it may be fitting probability calibration patterns that do not transport consistently.
- Do not pool fold-specific predictions into one headline AUC: each fold has a separately fitted model and probability scale.

## Conclusion

1. **Distance to the parent boundary is the dominant and reproducible dimension** in this panel. The sharpest change is between 0–2%, 2–5%, and 5–10%.
2. **ATR% may refine risk within the near-boundary region**, but the two-dimensional cells are sparse and the ATR response is non-monotonic. No robust ATR threshold is established.
3. **No stable out-of-sample interaction has been demonstrated.** Interaction models do not improve ranking consistently; spline models show fold instability.
4. The same broad distance gradient appears in H2 and the matched ordinary-timepoint control cohort. This remains a single-asset, single-market-history comparison, not external validation.
5. This result does not imply price direction, trend reversal, or an executable entry/exit rule.

## Reproduction outputs

The script writes:
- `response_surface13_cells.csv`: 4×4 quantile response surface by ALL/H2/control, with event-cluster bootstrap intervals;
- `response_surface13_fixed_bins.csv`: fixed-width distance × ATR table;
- `response_surface13_fixed_bins_cluster_ci.csv`: fixed-width cells with cluster intervals;
- `response_surface13_oot_metrics.csv`: fold-level out-of-sample metrics.

## Next research step

Test whether the distance gradient and any ATR refinement survive finer stratification by **lagged regime, direction, and event age**, while keeping the same event queues and chronological purging. Prioritize event-level support and calibration stability over finding a visually dramatic cell.
