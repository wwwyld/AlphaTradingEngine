# Hierarchical multi-timeframe trend architecture

## Status

Research design only. This change does not alter signals, sizing, execution,
or backtest results. The existing 15m/1h/4h strategy remains the control group.

## Problem being addressed

The current trend strategy consumes 15m execution candles plus 1h and 4h
trend candles. The regime classifier scores H1 and H4 only. It has no
year/quarter/month/week/day context, so a local 4h move can be mistaken for
the dominant market direction.

## Proposed hierarchy

| Layer | UTC interval | Responsibility |
|---|---|---|
| Macro | 1y | Long-horizon structural context |
| Strategic | 1q | Confirm or conflict with annual context |
| Intermediate | 1M | Monthly trend and structural regime |
| Swing | 1w | Weekly structure and swing direction |
| Environment | 1d | Daily volatility and trend persistence |
| Setup | 4h | Pullback/breakout setup |
| Confirmation | 1h | Confirm setup direction and momentum |
| Execution | 15m | Entry trigger and execution prices |

This is a hierarchy, not eight equal-weight votes. Higher intervals constrain
permitted directional exposure; lower intervals locate and time entries.

## Decision contract

Each timeframe produces a typed feature snapshot:
- direction: bullish, bearish, neutral, or unavailable;
- strength and volatility features;
- last fully closed candle timestamp;
- warmup/validity status;
- source interval and data-quality status.

The aggregator must not silently treat unavailable macro data as neutral.
Unavailable, conflicted, and neutral are distinct states.

Initial decision semantics (to be tested, not presumed profitable):

1. Annual and quarterly context define macro directional permission.
2. Monthly and weekly context determine whether the macro direction is
   confirmed, weakening, or in conflict.
3. Daily context classifies trend/range/volatility conditions.
4. 4h identifies the setup; 1h confirms it; 15m executes it.
5. A lower timeframe cannot reverse a higher-timeframe directional constraint.
6. A conflict may reduce risk or block a new entry; it must not force a
   reverse-side trade.
7. Long and short feature/configuration objects are independent. Do not assume
   mirrored thresholds are optimal; compare them using train-only selection
   and untouched chronological OOS folds.

## Data and look-ahead rules

- Build higher intervals only from the repository's local 1m history.
- Calendar intervals use UTC boundaries: month, calendar quarter, and calendar
  year; weeks begin Monday 00:00 UTC.
- A higher-timeframe candle is eligible only after its full interval closes.
- At a 15m decision timestamp, use the most recent higher-timeframe candle
  whose close time is strictly earlier than the decision timestamp. Never use
  the currently forming annual/quarterly/monthly candle.
- Aggregation must verify source continuity. Incomplete buckets, missing
  minutes, duplicated timestamps, and out-of-order input are rejected or
  explicitly marked incomplete; they are never presented as complete candles.
- Derived bars must preserve OHLCV semantics: first open, max high, min low,
  last close, sum volume.
- Derived caches must record source range, source checksum, interval, UTC
  convention, and aggregation version.

## Important data limitation

The current committed local 1m history begins in December 2023 and runs through
2026. It provides only about three annual observations, around twelve quarters,
and roughly three dozen months. That is not enough to fit or optimize annual
EMA periods or claim robust annual-regime statistics.

Therefore:
- annual candles are descriptive context only in this dataset;
- do not optimize yearly indicators from this sample;
- quarter/month/week/day layers can be explored with explicit warmup accounting;
- any annual indicator requiring more history must report unavailable rather
  than inventing a value;
- obtain longer local historical data as a separate data-governance task before
  treating annual features as statistically testable.

## Implementation sequence

1. Add deterministic UTC calendar aggregation and completeness tests.
2. Add a timeframe feature snapshot with closed-bar as-of lookup.
3. Add the hierarchical regime decision as a side-effect-free component.
4. Add independent long/short configuration without changing defaults.
5. Export per-trade timeframe snapshots and conflict reasons for attribution.
6. Run the unchanged baseline and new model on identical chronological folds.
7. Compare net PnL, drawdown, PF, fees, exposure, trade count, and monthly/quarterly
   stability. Retain the new model only if improvements survive OOS.

## Acceptance criteria

- Unit tests prove UTC bucket boundaries, leap-year handling, quarter/month
  boundaries, Monday week starts, OHLCV aggregation, missing-minute rejection,
  and incomplete-bucket rejection.
- As-of tests prove no higher-timeframe candle is visible before close.
- Identical input produces deterministic output.
- Existing baseline tests and reports remain unchanged.
- No direction is disabled and no live order path is enabled.
- Any claimed performance improvement is measured on untouched OOS data; a
  design document or passing unit test is not evidence of profitability.
