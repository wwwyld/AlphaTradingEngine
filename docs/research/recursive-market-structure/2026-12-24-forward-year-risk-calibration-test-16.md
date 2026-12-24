# Round 16 — Forward-year risk calibration and nonlinear distance response

Date: 2026-12-24  
Branch: `research/recursive-market-structure`  
Data: frozen round-09 H2/control panel; BTCUSDT 1m trade OHLC  
Scripts: `tools/research/temporal_calibration16.py` and `tools/research/temporal_calibration16_models.py`

## Question

Rounds 13–15 indicate that distance to the fixed parent boundary is a stable risk-ranking variable, but the absolute risk rate changes across calendar years. This round asks whether a model trained only on earlier data can produce calibrated next-24h risk estimates in a later year, and whether a nonlinear distance curve transports better than a linear distance term.

## Design

- Keep the H2/control event queues, fixed parent boundary, daily at-risk rows, and next-24h first 4h-close-crossing label unchanged.
- Reconstruct regime using the previous completed UTC daily bar only.
- 2025 test: train on event starts before 2025-01-01 minus a 30-day purge; 62 complete test events, 1,101 risk rows.
- 2026 test: expand training through event starts before 2026-01-01 minus a 30-day purge; 46 complete test events, 947 risk rows. The remaining later-start events are excluded because a complete 30-day outcome window is unavailable in the panel.
- Compare continuous distance, fixed distance bands, and training-fold-fitted distance splines. All models include event age, momentum direction, cohort, and lagged regime.
- Report AUC for ranking and Brier/LogLoss for probability quality. These metrics answer different questions.

## Forward-year model comparison

| Test year | Model | Test events | AUC | Brier | LogLoss | Observed mean | Predicted mean |
|---|---|---:|---:|---:|---:|---:|---:|
| 2025 | Continuous distance | 62 | 0.9192 | 0.02869 | 0.11726 | 3.27% | 5.11% |
| 2025 | Fixed distance bands | 62 | 0.8884 | 0.02923 | 0.12078 | 3.27% | 4.73% |
| 2025 | Spline distance | 62 | 0.9435 | 0.02668 | 0.09997 | 3.27% | 5.90% |
| 2026 | Continuous distance | 46 | 0.9312 | 0.01913 | 0.08238 | 2.11% | 3.79% |
| 2026 | Fixed distance bands | 46 | 0.9096 | 0.01910 | 0.08290 | 2.11% | 3.47% |
| 2026 | Spline distance | 46 | 0.9251 | 0.01964 | 0.07780 | 2.11% | 4.20% |

The spline improves ranking and Brier/LogLoss in 2025, but does not dominate in 2026: AUC is lower than the continuous model and Brier is worse, although LogLoss is slightly better. All three model forms overpredict the overall mean risk in both forward years.

## Where calibration breaks

Observed vs predicted next-24h risk by distance band:

| Year | Model | 0–2% observed / predicted | 2–5% observed / predicted | 5–10% observed / predicted | 10–20% observed / predicted |
|---|---|---:|---:|---:|---:|
| 2025 | Continuous | 28.57 / 13.96% | 5.16 / 9.66% | 0.31 / 5.23% | 0 / 1.81% |
| 2025 | Spline | 28.57 / 33.81% | 5.16 / 12.56% | 0.31 / 2.46% | 0 / 0.42% |
| 2026 | Continuous | 17.65 / 14.31% | 4.98 / 8.47% | 0.34 / 3.28% | 0 / 0.72% |
| 2026 | Spline | 17.65 / 30.96% | 4.98 / 9.60% | 0.34 / 1.36% | 0 / 0.21% |

The continuous model underestimates the near-boundary band in 2025 and overestimates the 2–10% bands by a large margin in both years. The spline better captures the sharp near-boundary shape in 2025, but overshoots the 0–2% band in 2026. This is evidence of a nonlinear relationship, but not yet a transportable probability curve.

## Interpretation

1. **Ranking transports better than probability calibration.** Forward-year AUC remains high, but the mean predicted probability is too high and the error is not evenly distributed across distance bands.
2. **The distance response is strongly nonlinear.** A single linear distance term smooths over the sharp risk drop from 0–2% to 2–5% and 5–10%.
3. **A spline is not automatically the answer.** It helps in 2025 but loses AUC and Brier ground in 2026; its near-band probability overshoots in 2026.
4. **A fixed distance-band model does not solve transportability.** It is slightly better calibrated in some 2026 cells but has lower AUC and remains overconfident in farther bands.
5. The effective test sets are only 62 and 46 events. These results are diagnostic, not a finished calibrated risk model.

## Conclusion

The current evidence supports using parent-boundary distance as a risk-ranking variable, but **does not support publishing a fixed probability lookup by distance**. Probability levels drift by year, and model shape can overfit a particular year's distance-risk curve. The next test should examine whether a calibration layer learned on one forward year transports to the next, without contaminating the base model's chronological training or event purge.

No result here predicts price direction or constitutes a trading signal.
