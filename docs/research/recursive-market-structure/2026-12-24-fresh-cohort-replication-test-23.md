# Round 23 — fresh H2/control cohort replication

Date: 2026-12-24  
Branch: `research/recursive-market-structure`  
Status: descriptive replication complete; independence and incremental-value questions remain unresolved.

## Why this is a fresh replication

The downloaded G40 artifact contains the 1-minute OHLC history but does not contain the original Round-09 `control_sample09_panel.csv`. The committed H2 event manifest is available. Therefore this round reconstructs a new control cohort from the raw bars and the H2 manifest. It does not claim to reproduce the original Round-09 random draw.

Raw input: `G40_price_bars_1m.csv`, 1,578,240 one-minute observations from 2023-12-01 through 2026-11-30 UTC. Bars were aggregated to UTC 4-hour and daily candles. The parent boundary follows the H2 convention: rolling five completed daily highs/lows shifted by three daily bars. Direction strata are taken from the H2 manifest; fresh controls are sampled from 4-hour timestamps with the same calendar year and 18-bar momentum direction.

## Event construction

- H2 manifest: 102 events.
- Eligible H2 events: 93.
- Rejected: 8 had already crossed the parent boundary before day-one risk observation; 1 lacked the full 31-day observation window.
- For each eligible event, a fixed parent boundary is retained.
- Day 1..30 risk observations are recorded; at each daily landmark, the next 4-hour close-bar sequence is checked for a first close crossing of the fixed parent boundary.
- The event leaves the risk set after its first positive label.
- Controls are sampled within H2 event-start year × direction strata, one per eligible H2 event, with at least 42 4-hour bars between selected controls.
- Controls exclude exact H2 timestamps but are not purged by 31 days from H2 starts. This is deliberate in the primary replication and is a major limitation, not a hidden assumption.

## Canonical draw (seed 240624)

| Metric | H2 | Fresh control |
|---|---:|---:|
| Events | 93 | 93 |
| Risk rows | 1,657 | 1,959 |
| Positive first-passage events | 54 | 46 |
| Row-weighted hazard | 3.2589% | 2.3481% |
| Equal-event mean event hazard | 15.9192% | 9.4738% |
| Median exposure rows | 18 | 30 |

Distance-to-parent-boundary bands:

| Distance | H2 rows / events / positives | H2 row hazard | Control rows / events / positives | Control row hazard |
|---|---:|---:|---:|---:|
| 0–2% | 90 / 48 / 29 | 32.22% | 92 / 37 / 24 | 26.09% |
| 2–5% | 289 / 63 / 22 | 7.61% | 299 / 59 / 19 | 6.35% |
| 5–10% | 461 / 65 / 3 | 0.65% | 596 / 75 / 2 | 0.34% |
| 10–20% | 568 / 47 / 0 | 0.00% | 687 / 61 / 1 | 0.15% |
| 20%+ | 249 / 22 / 0 | 0.00% | 285 / 25 / 0 | 0.00% |

The distance gradient is visible in both cohorts. This supports distance-to-boundary as a descriptive structural-risk variable; it does not establish a tradable signal or directional forecast.

## 20-seed control resampling

H2 remains fixed while the control draw changes across 20 deterministic seeds. H2 row hazard is 3.2589% in every row by construction. Control results:

- Row hazard: mean 2.8733%, SD 0.2670 percentage points, range 2.3481%–3.5603%.
- Equal-event mean hazard: mean 13.0942%, SD 2.2721 percentage points, range 9.4738%–19.9304%.
- Control positive events: mean 51.3, range 46–57.
- One seed had one stratum short by one control; all other seeds filled all strata.

The seeds are sensitivity draws from the same candidate universe, not independent replications. Do not interpret their standard deviation as an independent-sample confidence interval.

## Event-cluster bootstrap

A 2,000-replicate stratified event-cluster bootstrap (year × direction strata) was performed on the canonical seed. Differences are control minus H2:

- Equal-event mean hazard: -6.39 percentage points; percentile interval [-12.82, -0.03] pp.
- Row-weighted hazard: -0.94 pp; percentile interval [-2.19, +0.22] pp.
- Share of events ever positive: -8.76 pp; percentile interval [-22.58, +5.38] pp.

The event-weighted result is marginal and sensitive to cohort construction; row-weighted and positive-event-share intervals include zero. This is not robust evidence that H2 membership adds predictive value.

## Critical limitation: cross-cohort temporal overlap

The nearest control start is only 4 hours from an H2 start; median nearest gap is 3 days and the 90th percentile is 6.97 days. A feasibility audit found zero candidate controls in every year × direction stratum after excluding controls within 31 days of any eligible H2 start.

Therefore H2 and control windows are exposed to many of the same market episodes. The cohort contrast is not an independent matched comparison. It may reflect overlapping episodes, event selection, and different exposure lengths. The apparent H2 excess must not be described as causal or as incremental predictive information.

## What is established / not established

Established descriptively:
1. Parent-boundary distance has a steep, monotone empirical relationship with first close-crossing hazard in both cohorts.
2. The relationship appears in a newly sampled control cohort, not only in the H2 event set.
3. H2 events have shorter exposure because more of them terminate with a positive event.

Not established:
1. H2 adds value after controlling for distance, event age, direction, and prior-known market regime.
2. The H2/control difference survives non-overlapping time windows.
3. The empirical hazards are stable future probabilities or actionable trading thresholds.

## Next experiment

Do not force a 31-day purged control sample from strata where none exists. Instead, use non-overlapping calendar blocks or forward-time folds, train on earlier mature events, and test on later blocks. Compare distance-only against distance + H2 membership with identical risk-set construction, event-cluster uncertainty, and strict label maturity. Report if the available sample is too small rather than relaxing the purge silently.

No strategy code was changed. No live trading, direction forecast, or guaranteed probability is implied.
