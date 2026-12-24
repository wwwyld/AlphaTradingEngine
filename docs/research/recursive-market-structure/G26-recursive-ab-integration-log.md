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

## Current integration
The shared tournament now derives D1 from the exact local M1 tape and creates a new G28 group beside the unchanged G26 group. G28 starts from the same breakout-only trend signals and the same 2R activation / 1R trail execution config as G26. For each OOS fold it:
- fits the feature encoder using the fold's prior completed M15 close as the cutoff;
- builds only next-4H labels whose availability timestamp is at or before that cutoff;
- fits a fresh adaptive-memory model;
- predicts at each trend signal's completed M15 close and applies the overlay before the existing next-1m-open order adapter;
- falls back to the original G26 signal when fold training or an individual prediction is unavailable.

The initial G28 candidate uses pre-registered thresholds (adverse-state probability >= 0.75 veto; >= 0.55 reduce trend risk to 0.5x). These are fixed experiment constants, not tuned on OOS. The overlay does not change direction, stop/target geometry, grid orders, or execution settings. The runner exports a separate G28 trade ledger and fold ledger, plus model/prediction/veto/reduction/fallback counts.

## Remaining validation gates
- Confirm the G28 group builds and passes all C++ CI tests.
- Add per-fold diagnostics (selected depth, support, and sample count) to the exported report.
- Verify G26 replay parity against the pinned historical G26 ledger before interpreting G28.
- Audit the exact 1m/funding input checksums and compare G26's reconstructed trade ledger row by row.
- Only then run the full three-year A/B experiment and compare net PnL, PF, max drawdown, fold consistency, fees, slippage, funding, and direction-specific effects.

## Validation status
C++ CI passed for the full G28 integration on commit `55d7df5340affbf58b63b5e14e22515754567528` (Actions run `51613075154`). The first integration build caught missing recursive source linkage in the existing shared tournament test target; CMake linkage was corrected and the full build plus CTest then passed. This validates compilation and tests only. No three-year A/B backtest has been run, and no profitability claim is made.


## Three-year parity-gated execution started
- Workflow: `matrix-offline-backtest.yml`
- Run: [51613434899](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51613434899)
- This run reconstructs the local M1 and funding caches from committed, checksummed archives, runs G0–G27 plus G28, then downloads historical artifact run `51250303362` and byte-compares G26 trade/fold CSVs. Any G26 mismatch fails the job before the report is accepted.
- At launch, the job was in dependency installation; no backtest result exists yet.
