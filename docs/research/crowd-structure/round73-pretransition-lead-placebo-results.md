# Round 73 — pre-transition lead/placebo result

Date: 2026-12-24
Branch: `feat/g29-crowd-structure-overlay`
Workflow run: [51615655369](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51615655369)
Artifact: `g29-round73-pretransition-placebo-51615655369` (artifact ID 17780441277)

## Question

Does the crowd-ratio composition feature already move during the 30-to-5-minute window before a price-state transition, relative to matched stable-state control windows?

This is a lead/placebo diagnostic. It is not a causal identification design and does not establish tradable predictive power.

## Data and feature

- 72 preselected dates across 2024-01-15 to 2026-12-17; not a continuous three-year census.
- Binance Vision daily UM Metrics archives and matching BTCUSDT 5m kline archives.
- Publisher checksum verified for each downloaded archive.
- 19,867 aligned rows across the selected dates.
- The scalar composition feature used by the existing Round 72 research script is:
  `G = log(sum_toptrader_long_short_ratio) - 0.5 * (log(count_long_short_ratio) + log(count_toptrader_long_short_ratio))`.
- This is a relative ratio-composition statistic, not absolute net exposure, order flow, trader identity, or a validated "smart money" measure.
- Price state uses the prior 12 five-minute closes: up if return > +0.5%, down if < -0.5%, otherwise range.
- A transition requires the new state to persist for two subsequent rows and the old state to persist for at least two preceding rows; a 27-row event cooldown is applied.
- For each event, a stable control window is selected from the same old state and jointly matched on realized volatility and absolute return. Controls are not reused and their windows do not overlap within a date.
- Lead window is five 5-minute increments from 30 minutes before to 5 minutes before transition onset.

## Results

| Measure | Result |
|---|---:|
| Selected dates | 72 |
| Confirmed transitions | 217 |
| Matched transitions | 82 |
| Match coverage | 37.8% |
| Dates with at least one match | 47 |
| Control reuse | 0 |
| Control overlap pairs | 0 |
| Median daily net-change difference | 0.001728 |
| Date-bootstrap 95% CI, net change | [-0.001904, 0.004956] |
| Positive / negative dates, net | 27 / 20 |
| Median daily path-change difference | 0.005225 |
| Date-bootstrap 95% CI, path change | [0.000826, 0.006823] |
| Positive / negative dates, path | 31 / 16 |

The net endpoint-change statistic is inconclusive because its date-bootstrap interval includes zero. The path statistic is positive in this selected sample and its date-bootstrap interval excludes zero. This suggests elevated pre-transition movement in the composition feature, not a proven directional forecast.

| Year | Dates with matches | Matched events | Median daily net difference | Median daily path difference | Positive path dates |
|---|---:|---:|---:|---:|---:|
| 2024 | 15 | 26 | 0.001207 | -0.000836 | 6 / 15 |
| 2025 | 15 | 26 | 0.000983 | 0.003490 | 10 / 15 |
| 2026 | 17 | 30 | 0.004956 | 0.006353 | 15 / 17 |

Event-type pooled descriptive split:
- Range-to-up: 47 matches; median event-minus-control net change 0.001521; median path change 0.002848.
- Range-to-down: 35 matches; median event-minus-control net change 0.004053; median path change 0.005823.

These year/type splits are descriptive only; they are not independently powered or adjusted for multiple comparisons.

## Interpretation

1. The result weakens any simplistic claim that ratio-gap movement is purely a reaction after the price regime has already changed: some excess movement appears in the lead window.
2. It does **not** prove that the feature predicts transition direction, timing, or profitable entries. The test measures movement magnitude, not whether G rises or falls in a directionally useful way.
3. The path effect is not stable across calendar years in this selected sample: 2024's median daily path difference is slightly negative, while 2025 and 2026 are positive and larger. That drift weakens any claim of a stationary, reusable effect. The significant pooled path result with an inconclusive endpoint result is consistent with choppier/reversing pre-transition movement, not necessarily a clean directional buildup.
4. Only 82 of 217 events matched (37.8%); 47 dates contribute. Matching and stable-control eligibility can create selection bias. The 72 dates were selected and do not form a continuous time census.
5. Metrics archive field mapping and earliest historical public availability remain uncertified. Therefore the lead window cannot yet be claimed as point-in-time observable by a live strategy.

## Decision for G29

- Keep the current PIT gate closed for strategy use.
- Do not train or tune a directional trading overlay from this result.
- Next research should separate signed direction from absolute path variation, repeat the test with event-time block bootstrap / rolling-origin splits, report results by transition type, and run a stricter placebo at multiple pre-onset offsets.
- Require independent row-level archive/REST mapping and earliest-availability evidence before any historical C-group strategy backtest.
- If later PIT validation fails, this result remains descriptive archive research and must not be used as a live-available feature.

## Reproducibility

The exact source scripts are vendored on this branch:
- `tools/research/ratio_gap_persistence_horizons72.py`
- `tools/research/ratio_gap_pretransition_placebo73.py`

The workflow uploaded per-date raw archive ZIPs and `round73-results.json` with publisher checksum evidence. The artifact is retained by GitHub Actions until its expiration date.
