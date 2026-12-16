# Trailing Profit Protection OOS Experiment

This experiment adds G13 as a paired comparison against G1.

- G1: original matrix signals, original grid configuration, original execution costs and risk limits.
- G13: identical signal stream, grid configuration, execution costs and risk limits; only close-based trailing profit protection is enabled.
- Trailing activation baseline: 0.5R net of estimated entry/exit costs and funding.
- Trailing distance: 0.5R.
- Minimum locked profit: 0.05R after estimated exit costs.
- The trailing stop is updated only after a completed 1m candle close and becomes executable from the next 1m candle. This avoids assuming intrabar high/low ordering.
- In G13, the fixed take-profit target is disabled; the initial risk stop remains active.
- Both trend directions remain enabled. The same portfolio execution model and shared grid orders are retained.
- The experiment is offline and uses the repository's committed local BTCUSDT 1m cache. No live order submission is involved.

Required comparison: net return, max drawdown, profit factor, trade count, win rate, fees, slippage, funding, trend/grid attribution, and fold-by-fold stability. Do not promote the feature based on aggregate return alone. If G13 fails to improve out-of-sample risk-adjusted results, keep the baseline.

This is an experiment, not a profitability guarantee.


## Reporting integrity follow-up

The shared tournament artifact must include both `G13_matrix_trailing_profit_protection_trades.csv` and `G13_matrix_trailing_profit_protection_folds.csv`. Aggregate G13 metrics are not sufficient for diagnosis; review per-trade side, exit reason, holding duration, fees, slippage, and fold stability before changing the trailing parameters or promoting the feature.
