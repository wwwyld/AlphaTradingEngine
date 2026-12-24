# Round 63 — Long/short ratio disagreement audit

Date: 2026-12-24  
Status: exploratory archive analysis executed; endpoint semantics and point-in-time availability remain uncertified

## Objective

Explore whether three candidate Binance Metrics fields move together or diverge:

- `count_long_short_ratio` — candidate global account long/short ratio.
- `count_toptrader_long_short_ratio` — candidate top-trader account ratio.
- `sum_toptrader_long_short_ratio` — candidate top-trader position ratio.

These represent different denominators and populations. In particular, account-count ratios must not be conflated with position-size ratios, and "top trader" must not be simplified to all professional traders or whales.

## Reproducibility

- Script: [`long_short_disagreement63.py`](../../../tools/research/long_short_disagreement63.py)
- Workflow: [`round63-long-short-disagreement.yml`](../../../.github/workflows/round63-long-short-disagreement.yml)
- PR CI run: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51513416825
- Artifact ID: `17739205363`
- Artifact: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51513416825/artifacts/17739205363
- Dates: 2026-06-24, 2026-11-15, 2026-12-22.
- Per date: 288 Metrics rows, 288 valid joint rows, 288 unique Metrics timestamps; 5m Kline archive contains 288 candles plus header.
- All six Metrics/Kline archive ZIPs passed publisher SHA256 verification.

## Finding 1 — no absolute-side disagreement in the three sampled days

All three candidate ratios were above 1 on every one of the 864 joint observations:

| Date | Global account ratio median | Top-trader account ratio median | Top-trader position ratio median |
|---|---:|---:|---:|
| 2026-06-24 | 2.0681 | 2.1381 | 1.1266 |
| 2026-11-15 | 2.8538 | 3.2611 | 1.8398 |
| 2026-12-22 | 2.5085 | 2.7909 | 2.0903 |

For each date, the directional pattern was `L|L|L` for all 288 observations; zero within-day absolute-side pattern changes were recorded. Here L means ratio > 1, not a percentage share.

Thus these three days contain no example where one candidate ratio is above 1 and another below 1. This is a narrow sample result, not a market-wide statement.

## Finding 2 — account ratios move together; position ratio often moves differently

Pearson correlation of 5-minute first differences of log ratios:

| Date | Global account vs top-trader account | Global account vs top-trader position | Top-trader account vs top-trader position |
|---|---:|---:|---:|
| 2026-06-24 | 0.992 | -0.371 | -0.339 |
| 2026-11-15 | 0.921 | -0.403 | -0.148 |
| 2026-12-22 | 0.991 | -0.765 | -0.736 |

Sign disagreement in consecutive 5-minute log-ratio changes:

| Date | Account-count pair opposite | Global account vs position opposite | Top-trader account vs position opposite |
|---|---:|---:|---:|
| 2026-06-24 | 24/287 | 128/287 | 146/287 |
| 2026-11-15 | 16/287 | 204/287 | 194/287 |
| 2026-12-22 | 15/287 | 156/287 | 147/287 |

The account-count measures have highly aligned short-term changes. The position-ratio field often changes in the opposite direction, especially on 2026-11-15 and 2026-12-22. This is a more interesting result than absolute-side disagreement: account breadth and position weighting may be telling different stories.

It does **not** identify the mechanism. A ratio can change because its numerator changes, its denominator changes, or both. These aggregates do not show which accounts traded, whether positions were opened/closed, or whether long/short exposure changed in absolute size.

## Finding 3 — exploratory market-state differences

A deliberately coarse trailing-1h price state was used: up if return > +0.5%, down if return < -0.5%, otherwise range. The following are mean log ratios under the zero-offset alignment. These are descriptive, not a point-in-time test.

| Date | State | Global account | Top-trader account | Top-trader position |
|---|---|---:|---:|---:|
| 2026-06-24 | Down | 0.830 | 0.870 | 0.139 |
|  | Range | 0.777 | 0.801 | 0.119 |
|  | Up | 0.872 | 0.895 | 0.100 |
| 2026-11-15 | Down | 1.046 | 1.197 | 0.611 |
|  | Range | 1.053 | 1.187 | 0.605 |
|  | Up | 1.087 | 1.217 | 0.586 |
| 2026-12-22 | Down | 0.898 | 1.008 | 0.747 |
|  | Range | 0.942 | 1.053 | 0.735 |
|  | Up | 0.959 | 1.060 | 0.744 |

State counts and mean log ratios were checked at Metrics-to-Kline offsets of -5m, 0m, and +5m. The broad descriptive ordering was similar, but this does not certify the Metrics timestamp's observation time or the earliest availability of the value. The state classifier also has small up/down samples on some days.

## Interpretation

The exploratory pattern is:

1. All three candidate fields remained on the long-dominant side (>1) in these sampled days.
2. Global-account and top-trader-account ratios changed together at 5-minute frequency.
3. The top-trader position ratio's short-term changes were often opposed to both account-count ratios.
4. The price-state association varied by date and field; there is no basis for a stable universal rule from three daily samples.

This may reflect a distinction between the number of accounts leaning long and the relative size of top-trader long versus short positions. It is not evidence of a retail-versus-whale causal mechanism.

## Limitations and data gates

- Metrics field-to-REST mappings are still candidate mappings, not certified by historical row-level endpoint reconciliation.
- Top-trader account and position endpoints require API-key access; this experiment did not request, store, or bypass credentials.
- Historical archive republication and `create_time` semantics can vary. The timestamp-offset exercise is a sensitivity check, not an observation-time contract.
- Three selected daily samples are not a representative sample of the three-year market.
- 5-minute observations within a day are serially dependent; the 287 changes per day are not 287 independent experiments.
- The 1-hour price-state definition and ±0.5% thresholds are exploratory.
- No causal inference, psychological measurement, predictive edge, or trading signal is established.

## Decision

Round 63 establishes a descriptive hypothesis worth testing on a broader sample:

**Account-count ratios may share a common short-term component, while the top-trader position ratio contains a distinct or sometimes opposing component.**

Do not put these fields into the strict point-in-time model yet. The next test should expand to month-stratified dates across 2023–2026, preserve archive object versions, quantify day-level uncertainty, and separately resolve timestamp and endpoint semantics.
