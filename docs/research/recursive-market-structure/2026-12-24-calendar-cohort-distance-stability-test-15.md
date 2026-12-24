# Round 15 — Calendar-year and cohort stability of the distance gradient

Date: 2026-12-24  
Branch: `research/recursive-market-structure`  
Data: frozen round-09 H2/control event panel, BTCUSDT 1m trade OHLC history  
Reproduction: `python tools/research/calendar_cohort15.py`

## Question

The previous rounds found a strong distance-to-parent-boundary gradient, but the combined three-year risk rate may hide calendar changes. This round separates **ranking stability** from **probability-level stability** and checks H2 and ordinary-timepoint controls independently.

## Method

- Keep the round-09 event queues, fixed parent boundaries, daily at-risk rows, and next-24h first 4h-close-crossing label unchanged.
- Assign each event to the UTC calendar year of its event start, not the year of each later daily row.
- Compare fixed percentage-distance bands: 0–2%, 2–5%, 5–10%, 10–20%, and 20%+.
- Report whole-event cluster bootstrap 95% intervals.
- 2023 is a partial-year cohort with only two H2 and two control events; it is shown in the output but excluded from year-to-year conclusions.

## Combined cohort by event-start year

| Year | Distance | Rows | Events | Positive events | Risk rate | Cluster 95% CI |
|---|---|---:|---:|---:|---:|---:|
| 2024 | 0–2% | 26 | 20 | 15 | 57.69% | 38.23–80.95% |
| 2024 | 2–5% | 133 | 38 | 15 | 11.28% | 6.49–17.53% |
| 2024 | 5–10% | 257 | 50 | 5 | 1.95% | 0.40–3.99% |
| 2025 | 0–2% | 84 | 39 | 24 | 28.57% | 21.43–37.98% |
| 2025 | 2–5% | 213 | 43 | 11 | 5.16% | 2.74–7.98% |
| 2025 | 5–10% | 326 | 45 | 1 | 0.31% | 0–1.06% |
| 2026 | 0–2% | 55 | 24 | 11 | 20.00% | 10.96–32.61% |
| 2026 | 2–5% | 207 | 33 | 11 | 5.31% | 2.65–9.30% |
| 2026 | 5–10% | 295 | 34 | 1 | 0.34% | 0–1.25% |

The same ordering appears in all three full years: 0–2% has the highest observed risk, 2–5% is materially lower, and 5–10% is much lower again. However, the level changes substantially: the 0–2% rate falls from 57.69% in 2024 to 28.57% in 2025 and 20.00% in 2026. Therefore the combined-sample 30.36% is not a stable probability estimate.

## H2 and control cohorts separately

| Year | Cohort | Distance | Rows | Events | Positive events | Risk rate |
|---|---|---|---:|---:|---:|---:|
| 2024 | H2 | 0–2% | 15 | 13 | 11 | 73.33% |
| 2024 | Control | 0–2% | 11 | 7 | 4 | 36.36% |
| 2024 | H2 | 2–5% | 73 | 21 | 8 | 10.96% |
| 2024 | Control | 2–5% | 60 | 17 | 7 | 11.67% |
| 2025 | H2 | 0–2% | 49 | 21 | 12 | 24.49% |
| 2025 | Control | 0–2% | 35 | 18 | 12 | 34.29% |
| 2025 | H2 | 2–5% | 104 | 20 | 6 | 5.77% |
| 2025 | Control | 2–5% | 109 | 23 | 5 | 4.59% |
| 2026 | H2 | 0–2% | 21 | 11 | 5 | 23.81% |
| 2026 | Control | 0–2% | 34 | 13 | 6 | 17.65% |
| 2026 | H2 | 2–5% | 81 | 16 | 6 | 7.41% |
| 2026 | Control | 2–5% | 126 | 17 | 5 | 3.97% |

The same broad distance gradient is visible in both cohorts in each full year. The exact near-boundary risk differs between H2 and control and the small cell counts make the estimates noisy. This supports the earlier finding that the gradient is not unique to H2 selection, but it does not establish external-market generality.

## Interpretation

1. **Ranking is more stable than the absolute probability.** Nearer distance consistently means higher observed next-24h boundary-crossing risk across 2024–2026.
2. **The probability level is non-stationary.** A fixed 0–2% distance band did not carry one constant risk rate across years.
3. **H2 is not the source of the entire gradient.** The ordinary-timepoint control cohort shows the same broad ordering.
4. **No zero-risk claim is justified.** Zero observed positives in a finite year/band is not proof that the event cannot occur.
5. The analysis is conditional on the frozen event design and a single BTCUSDT history. It does not predict price direction and is not a trading rule.

## Next research step

Treat distance as a candidate risk-ranking variable, not a fixed probability lookup. Test rolling/expanding temporal calibration: fit on past years, predict the next calendar block, then check whether recalibration of the risk level is needed while preserving the same distance ranking. Keep event-level purging and cluster uncertainty.
