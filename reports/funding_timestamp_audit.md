# Funding settlement timestamp audit

## Scope

This is a source-level timing audit only. It does not change strategy signals, sizing, order execution, or the current funding implementation. The current G26/G28 baseline remains the frozen reproducibility reference; funding timing is a known model limitation, not a retroactive adjustment to the baseline.

## Findings

### 1. The loader discards the settlement sub-minute timestamp

The normalized archive contains:

`timestamp_ms,mark_price_source_time_ms,mark_price_1m_open,funding_rate,mark_price_lag_ms`

The loader validates that the mark source is the containing 1m candle open, validates the source lag, then normalizes the settlement time with:

`minuteOpenTs = ts - (ts % 60000)`

and stores `FundingEvent{minuteOpenTs, mark, rate}`. The audit log reports the count of events whose original timestamp was not the minute open. The current historical run reported 1,177 such events.

Consequently, a settlement that actually occurs at 00:00:00.001 is represented as 00:00:00.000. The engine cannot distinguish an event at the candle open from one milliseconds later.

### 2. The execution loop settles funding before processing the bar's regime and order events

At each 1m bar open, the execution loop currently:
1. expires pending orders;
2. applies every funding event whose stored timestamp is less than or equal to the bar open;
3. processes regime transitions and subsequent execution logic.

Funding is charged only to positions that exist when step 2 runs, and only when the funding timestamp is not earlier than the position's entry bar open.

This creates a boundary-ordering ambiguity when a position changes at the same 1m open as a settlement whose real timestamp is slightly later:
- A position closed at the bar open may be charged even though it was closed before the actual settlement.
- A position opened at the bar open may not be charged even though it existed by the actual settlement.
- Minute OHLC alone cannot recover the true ordering of fills that occurred inside the minute.

This is a timestamp-resolution problem, not proof that every funding payment is wrong.

### 3a. Remaining intraminute ambiguity after timestamp preservation

The current engine has only 1m OHLC execution bars. It therefore cannot replay the exact ordering of a settlement at (for example) open + 1ms and a stop/limit fill later in that same minute. The implemented convention defers a sub-minute settlement to the next executable 1m open. This correctly distinguishes bar-open entries/exits from a settlement a millisecond later, but it can still misclassify a position that exits intraminute before the next bar open. It is a deterministic approximation, not exchange-timestamp-exact accounting. A true fix requires finer-grained execution/fill timestamps or an explicit intrabar event model; do not claim exact funding attribution from 1m OHLC alone.


### 3. The funding mark is a minute-open proxy

The archive currently supplies the 1m open mark price and a source-time/lag check. It does not provide a mark price sampled at the exact settlement millisecond. Retaining the exact settlement timestamp alone will therefore improve event ordering but will not make the settlement valuation exact.

## Required test matrix before changing behavior

The execution tests should add deterministic, small fixtures for:

| Case | Setup | Required assertion |
|---|---|---|
| Existing long, positive rate | Long is open before settlement | Funding payment is negative |
| Existing short, positive rate | Short is open before settlement | Funding payment is positive |
| Long/short, negative rate | Repeat both sides with negative rate | Payment signs reverse |
| Entry at bar open, settlement at open + 1ms | Position exists before settlement | Position is charged once |
| Exit at bar open, settlement at open + 1ms | Position is closed before settlement | Closed position is not charged |
| Entry after settlement | Entry timestamp is later than settlement | Position is not charged |
| Multiple settlements | Two ordered settlements while position is open | Each is charged exactly once |
| Invalid/out-of-order timestamps | Malformed funding sequence | Fail closed or reject deterministically |

The existing execution test only checks that an intra-minute funding point is accepted and that a negative timestamp is rejected; it does not assert these position-boundary semantics.

## Safe implementation sequence

1. Preserve the original `settlementTimestampMs` in the funding event model. The loader now retains the exact settlement timestamp rather than flooring it to the minute open; the mark source remains separately validated as the containing 1m open.
2. Define the timestamp semantics of fills. If the simulator only knows a fill at a 1m bar open, represent it explicitly as a bar-open event; do not invent sub-minute fill times.
3. Process funding against a chronological event timeline. For a settlement at open + 1ms, a position entered at the open is eligible and a position exited at the open is not. For a fill whose true intra-minute time is unknown, keep a documented deterministic approximation rather than claiming exact ordering.
4. The execution tests now cover two critical `bar.open + 1ms` cases: an open-time exit is not charged, and an open-time entry is charged once. The test suite now covers the complete sign matrix (long/short × positive/negative rate), multiple ordered settlements, duplicate timestamps, and out-of-order timestamps.
5. Separately decide whether the valuation mark remains the 1m open proxy or whether a settlement-time mark series can be sourced and validated. Report the chosen source and lag.
6. Re-run the frozen G26/G28 baseline and compare ledger parity. Any intentional funding-model change must be reported as a new model version; do not overwrite the historical baseline.

## Acceptance criteria

- Original settlement timestamps survive ingestion without minute-floor normalization.
- Funding event order is stable and duplicate/invalid events are rejected deterministically.
- Long/short and positive/negative rate sign tests pass.
- Open-before-settlement and close-before-settlement boundary tests pass.
- No funding payment is duplicated or applied to a position outside its holding interval.
- Reports disclose the mark-price source and its temporal resolution.
- Existing strategy and execution behavior outside funding accounting remains unchanged, or every changed behavior is explicitly isolated and explained.

## Current status

**Partial implementation committed; full validation pending.** The loader now preserves original settlement timestamps, and deterministic boundary tests cover open-time entry/exit versus a settlement at `bar.open + 1ms`. The execution loop applies sub-minute settlements at the next executable 1m open. This is a declared minute-resolution convention, not exact intraminute replay. The funding mark is still the 1m-open proxy. The next-open convention does not resolve intraminute stop/limit ordering. CI has not yet validated these changes, and the C++ test binary has not yet been built in this environment.
