# G26 recursive A/B integration — engineering log

## Baseline provenance
- Parent commit: `d5a67fc3f49dfb09b7616ae04b5a36ca7fb9e6c5`
- Branch: `feat/g26-recursive-ab-duel`
- Baseline group: G26 breakout-both + 2R activation / 1R trail, with original shared-account execution semantics.
- Historical data and funding inputs remain the exact local cache inputs used by the baseline runner. No new source or remote download is introduced by this branch.

## Why this branch exists
The first recursive-state implementation branch did not contain the G26 offline runner in its ancestry. This branch is deliberately based on the exact G26 source commit so model integration and the baseline execution engine live in one source tree. Existing G0–G27 code is not to be edited in place; A/B must be a new experiment group and preserve G26 unchanged.

## Implemented preparation components
1. `DailyCandleAggregator`: strict UTC D1 aggregation from continuous local M1 data. Complete days only; partial edge days are omitted; gaps, duplicates, timestamp misalignment, and incomplete interior days are rejected.
2. `RecursiveTransitionSampleBuilder`: for each completed 4H decision bar, uses the next completed 4H regime as the label and stamps `labelAvailableAtMs` to that next bar's close. A sample enters a training set only if its label is mature by the explicit fold cutoff.
3. Existing `RecursiveStateFeatureEncoder` remains fold-fitted: volatility quantiles use only 4H observations at or before the training cutoff; feature lookup is by decision timestamp and completed-bar close time.
4. Existing `AdaptiveMemoryTransitionModel` performs chronological prequential validation and reveals training labels only after their availability timestamp.

## Current runner change
The offline runner now derives the D1 series from the already-loaded, locally validated M1 tape. This does not alter G26 signals or orders. The D1 series is prepared for the fold-local encoder; it is not yet wired into an A/B signal stream.

## Required next integration
- Generate original G26 signals once, unchanged.
- For each OOS fold, fit a fresh encoder and transition model using only samples with `labelAvailableAtMs <= foldStartTime`.
- Calibrate overlay thresholds using training-only prequential predictions; freeze them throughout that fold's OOS interval.
- Apply overlay only to the trend signal risk multiplier / entry permission before shared-order conversion. Never change side, stop/target geometry, grid orders, fees, slippage, funding, leverage, or position accounting.
- Record per-fold model depth, support, threshold, overlay veto/reduction/fallback counts, and all trade rows.
- If training support or prediction is unavailable, fall back to the exact G26 signal unchanged.
- Prove A replay parity against the pinned G26 ledger before accepting B results.

## Validation status
C++ CI is running on this branch. Passing unit tests would establish component behavior only; it would not establish replay parity or profitability. No three-year A/B backtest has been run.
