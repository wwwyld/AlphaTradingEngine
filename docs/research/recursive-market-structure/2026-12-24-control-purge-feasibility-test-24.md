# Round 24 — non-overlap feasibility and control-purge sensitivity

Date: 2026-12-24  
Branch: `research/recursive-market-structure`  
Purpose: quantify how much control sample remains after excluding controls near H2 event starts.

## Why this test matters

Round 23 showed that the fresh control sample can start as close as four hours to an H2 event. Because each risk event has up to a 30-day outcome horizon, those cohorts can share the same market episode. Round 24 measures the candidate-pool loss as the exclusion radius around H2 event starts increases.

The same 1m OHLC input, UTC 4h aggregation, daily parent-boundary construction (rolling five daily extremes shifted by three days), 18-bar momentum direction, H2 manifest, and eligible H2 event starts from Round 23 were used. Candidate controls must have a complete 31-day observation window and must not already have crossed the fixed parent boundary at the start or during the pre-risk six-bar interval.

## Candidate feasibility before enforcing control-to-control spacing

| H2 exclusion radius | Candidate controls remaining | Required controls |
|---|---:|---:|
| 0 days | 5,966 | 93 |
| 1 day | 5,065 | 93 |
| 3 days | 2,919 | 93 |
| 7 days | 573 | 93 |
| 14 days | 74 | 93 |
| 21 days | 4 | 93 |
| 30 days | 0 | 93 |

At 30 days, every year × direction stratum has zero eligible candidates. At 14 days, only 74 candidates remain across all strata, fewer than the 93 required. At 7 days, the 2023 downtrend stratum already has zero candidates.

## Actual greedy draw feasibility

The experiment also applies the Round-23 control spacing rule: selected controls must be at least 42 four-hour bars (7 days) apart from one another. Across 20 deterministic seeds:

- 3-day H2 exclusion: all 20 draws successfully select 93/93 controls.
- 7-day H2 exclusion: only 19–22 controls can be selected per draw.
- 14-day H2 exclusion: only 3–4 controls can be selected per draw.
- 30-day H2 exclusion: no controls can be selected.

This shows that a 3-day start purge is feasible but does not solve 30-day outcome-window overlap. A 7-day or longer H2 start purge makes the same-size control design infeasible under the existing spacing and year × direction constraints.

## Interpretation

The Round-23 H2/control contrast cannot be upgraded into an independent-cohort comparison by simply adding a conventional 30-day purge: the required sample disappears. Relaxing the purge to three days would preserve sample size but leave substantial outcome-window overlap and would not solve the dependence problem.

Therefore:
1. Do not claim that H2 membership has incremental predictive value based on the Round-23 cohort contrast.
2. Do not silently weaken the purge to retain sample size.
3. Redirect the next experiment toward forward-time validation within H2, where events are split by calendar time and labels must be fully mature before each test fold.
4. Test whether distance-to-boundary remains calibrated in later periods, and separately test whether event age, direction, and lagged daily regime add value.

## Reproducibility

Script: `tools/research/control_purge_feasibility24.py`.  
The script emits per-stratum candidate counts by purge radius and 20-seed greedy draw summaries. No strategy code is changed.
