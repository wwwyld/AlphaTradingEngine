# Sparrow long-side swap experiment

## Signal definition
- Input: completed BTCUSDT 5-minute candles aggregated from the committed 1-minute archive.
- Long entry: EMA20 crosses above EMA50.
- Long exit: EMA50 crosses below EMA100 and the completed signal candle is bearish.
- Signal timestamp: the 5-minute candle close. A fill must use the first executable 1-minute open strictly after that timestamp.

## Portfolio controls
- Preserve the existing short-side signal model and dynamic-grid sleeve.
- Preserve shared account, 1% risk budget, 1x gross leverage cap, fees, slippage and historical funding.
- Do not add a new stop or take-profit to the Sparrow rule in the first fidelity run. Record MAE/MFE and tail loss separately.

## Acceptance
The new C++ signal generator is not yet the portfolio replacement. The portfolio integration must carry 5-minute entry and exit events into the shared 1-minute execution engine without mapping them onto 15-minute bars. Compare the unchanged baseline against Sparrow-long + baseline-short + unchanged-grid over identical full-history OOS folds.
