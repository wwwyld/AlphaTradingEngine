# Round 77 — continuous three-year crowd transition census

Date: 2026-12-24
Workflow: [51619028793](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51619028793) — completed successfully.
Artifact: `g29-round77-continuous-census-51619028793` (ID 17782195898).

## Question

Do the exploratory crowd-composition path features from Rounds 73–76 retain their ability to distinguish pre-transition windows from matched stable-state controls when tested on a continuous three-year archive rather than 72 selected dates?

This is archive-only, non-directional classification research. It is not a strategy backtest or a live alert precision estimate.

## Data coverage and integrity

- Period: 2024-01-01 through 2026-12-17.
- Daily Metrics + BTCUSDT 5m kline archive pairs expected: 1,082.
- Archive pairs downloaded: 1,082 / 1,082; no missing dates.
- Publisher SHA256 verifications: 2,164.
- Deduplicated 5m candles: 311,616.
- Contiguous candles with sufficient lookback: 311,604.
- Metrics rows aligned to eligible 5m candles: 311,400 (99.9345%).
- Continuous aligned rows used: 311,400.

Publisher checksums establish archive integrity, not field semantics or historical public availability.

## Event and control construction

- Price state: one-hour return from the previous 12 completed 5m closes; up above +0.5%, down below -0.5%, otherwise range.
- Transition: new state persists for two subsequent rows; old state persists for at least two preceding rows; minimum 27-bar event cooldown.
- Confirmed transitions: 3,825 (2024: 1,455; 2025: 1,152; 2026: 1,218).
- Controls: same UTC day, same prior price state, stable through the 27-bar follow-up; matched on realized volatility and absolute return.
- Matching scale parameters are fit on 2024 only and frozen for later years.
- Control windows do not overlap; control reuse is zero.
- Matched events: 1,337 / 3,825 (34.95%) across 787 dates (2024: 436; 2025: 443; 2026: 458).
- 2025–2026 test set: 901 pairs across 529 dates.

The unmatched 65.05% of transitions are not represented in the matched classification result. Coverage and selection are material limitations.

## Frozen 2024 threshold, 2025–2026 time-out results

| Feature path | 2024 threshold | OOS AUC | AUC date-bootstrap 95% CI | OOS balanced accuracy | BAcc 95% CI |
|---|---:|---:|---:|---:|---:|
| Position/account gap | 0.015432 | 0.6252 | [0.6020, 0.6504] | 57.33% | [55.64%, 59.11%] |
| Composite G | 0.015384 | 0.6256 | [0.6000, 0.6495] | 57.66% | [55.86%, 59.51%] |
| Cohort-disagreement norm | 0.007600 | 0.6270 | [0.6038, 0.6491] | 58.16% | [55.90%, 60.24%] |

Operating characteristics at the Youden-J threshold:

| Feature | Sensitivity | Specificity |
|---|---:|---:|
| Position/account gap | 30.19% | 84.46% |
| Composite G | 33.74% | 81.58% |
| Cohort-disagreement norm | 61.04% | 55.27% |

The top AUC is only 0.627. The position/account gap threshold misses about 70% of the matched transition windows. The disagreement norm captures more but has a high false-positive rate. Neither is a strong operational gate.

## Year-by-year stability

| Feature | 2025 AUC / BAcc | 2026 AUC / BAcc |
|---|---:|---:|
| Position/account gap | 0.621 / 57.1% | 0.632 / 57.5% |
| Composite G | 0.615 / 57.1% | 0.638 / 58.2% |
| Cohort-disagreement norm | 0.622 / 58.2% | 0.634 / 58.1% |

The full continuous sample removes much of the apparent strength observed in the 72-date selected sample (Round76 position/account gap AUC 0.690). The selected-date result was optimistic and does not generalize at the same strength.


## Transition-type coverage caveat

The 1,337 matched pairs are not evenly distributed across all possible state transitions:
- Range → up: 672
- Range → down: 663
- Up → range: 2
- Down → range: 0

Therefore this matched analysis is effectively a **range-breakout study**, not a balanced study of every transition among uptrend, downtrend, and range. Trend-to-range events were overwhelmingly unmatched under the strict same-day stable-control requirement. This is a major selection limitation.

Exploratory 2025–2026 split by the two well-represented transition types, using the overall 2024-frozen thresholds:

| Feature | Range → down AUC / BAcc | Range → up AUC / BAcc |
|---|---:|---:|
| Position/account gap | 0.633 / 56.9% | 0.618 / 57.8% |
| Composite G | 0.631 / 57.3% | 0.620 / 58.0% |
| Cohort-disagreement norm | 0.646 / 59.3% | 0.607 / 57.0% |

These splits are descriptive and not separately powered. They do not show a strong, stable transition-specific advantage.

## Interpretation and decision

1. There is a weak but measurable archive-sample association between crowd-ratio path variation and selected transition windows (AUC around 0.625–0.627).
2. No component clearly dominates. Position/account disagreement is not meaningfully better than composite G or the disagreement norm.
3. The modest balanced accuracy and sensitivity/specificity trade-offs do not justify an independent G29 risk gate.
4. This is still a researcher-defined event/control classification. It does not estimate live precision, net P&L, drawdown reduction, or incremental value over G28.
5. The selected 72-date result materially overstated the apparent separation. Use the continuous census as the stronger evidence.
6. **Decision: do not activate G29 and do not integrate the crowd feature into G28 yet.** Keep it as a low-priority research covariate only. The next meaningful test would be a fresh, independent event definition and a direct G28-vs-G28+G29 risk-adjusted backtest, but only after point-in-time data eligibility is proven.

## PIT and timestamp caveats

The archive timestamps align with 5m kline open-time rows for 99.9345% of eligible candles. This is only an archive timestamp alignment statistic. Binance's official REST documentation describes the ratio endpoint timestamp as the measurement-period end time; the archive `create_time` mapping to that period-end convention has not yet been reconciled. Do not infer that a metric row was available at its `create_time` timestamp.

The official USDⓈ-M ratio REST endpoints expose only the latest 30 days; the two top-trader endpoints require an API key. The hosted runner's recent REST request was blocked with HTTP 451. Therefore historical earliest-public-availability remains unproven and the features remain prohibited for PIT strategy use.

## Reproduction

Script: `tools/research/ratio_gap_continuous_census77.py`
Workflow: `g29-round77-continuous-census.yml`
Artifact contains the full summary, all matched event/control pairs, and SHA256 hashes for each daily archive pair.
