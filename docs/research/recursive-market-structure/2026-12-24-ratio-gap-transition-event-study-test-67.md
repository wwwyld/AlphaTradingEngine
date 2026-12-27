# Round 67 — Ratio-gap event study around price-state transitions

## Status

The GitHub Actions run completed successfully and produced a checksum-verified artifact. The first-pass numerical pattern is interesting, but a control-selection defect was found during code review. Treat the reported event-versus-control contrasts as **exploratory and provisional**, not as a validated matched-control estimate.

- Workflow run: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51515608302
- Artifact ID: 17738263744
- Branch: `research/recursive-market-structure`
- Script: [ratio_gap_transition_event_study67.py](../../../tools/research/ratio_gap_transition_event_study67.py)

## Sample and construction

- 72 sampled dates spanning 2024-01 through 2026-12.
- Each date downloaded one official Binance USD-M Metrics ZIP and one BTCUSDT 5m Kline ZIP; all 144 publisher SHA256 checks passed.
- The gap is
  `G = log(top-trader position ratio) - 0.5 * [log(global account ratio) + log(top-trader account ratio)]`.
- Price state is defined from trailing 1h close return: up above +0.5%, down below -0.5%, otherwise range.
- A transition requires the new state to persist for three bars and the previous state to have persisted for three bars.
- The same-day control candidate must remain in the event's prior state across the 13-bar window and is selected by nearest trailing 1h realized volatility.
- Joins are repeated at -5m, 0m and +5m offsets. These are sensitivity offsets, not certified observation-time mappings.

## First-pass results (before control-overlap correction)

| Metrics offset | Event pre absolute G change | Control pre absolute G change | Event post absolute G change | Control post absolute G change |
|---|---:|---:|---:|---:|
| -5m | 0.01131 | 0.00575 | 0.01581 | 0.00639 |
| 0m | 0.01037 | 0.00674 | 0.01518 | 0.00611 |
| +5m | 0.01160 | 0.00618 | 0.01510 | 0.00673 |

At zero offset, the script found 312 confirmed transitions and 225 matched-control records. Across the 62 dates with both event and control means, the daily event-minus-control median was +0.00400 before transitions (43 positive days, 19 negative) and +0.00739 after transitions (52 positive, 10 negative). These daily contrasts are descriptive and are not independent event-level evidence.

## Critical implementation finding

The matching loop selects the nearest volatility control separately for each event but does not reserve a selected control for that event. Reconstructing the exact zero-offset selection from the artifact showed:

- 312 events;
- 225 control records;
- 57 control reuses beyond the first use, across 32 dates;
- 192 pairs of selected control windows whose centers are less than 13 bars apart, so their 13-bar windows overlap.

Therefore the control sample is not one-to-one and its observations are not independent. Repeated/overlapping controls can overweight particular stable periods and distort the event-control mean. The event windows themselves are separated by the script's 13-bar event spacing rule, but the control windows are not similarly de-overlapped.

## Interpretation

The first-pass pattern suggests that the relative account-position composition gap varies more around price-state transitions than around the selected stable-state periods. The pattern is directionally consistent across the three timestamp offsets and across most sampled dates.

However, because the controls are reused and overlap, this is not yet a valid matched comparison. It does **not** establish that the ratio gap anticipates transitions, causes transitions, measures crowd psychology, or provides a trading edge.

There are additional hard limits:
- The three Metrics columns remain candidate mappings; historical row-level REST reconciliation is incomplete.
- Metrics observation time and earliest public availability are not certified.
- G is a relative composition measure, not absolute exposure, trader identity, or direct buying/selling pressure.
- Dates are sampled monthly and intraday observations are serially dependent.

## Required next test

Round 68 should rerun the same event definition with controls selected **without replacement** and with control windows mutually separated by at least 13 bars. It should report match coverage, volatility-distance balance, event/control day-level contrasts, transition-type stratification, and sensitivity to the price-state threshold. Keep the original Round-67 output unchanged as the uncorrected baseline.