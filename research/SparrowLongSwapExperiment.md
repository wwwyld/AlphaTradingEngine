# Sparrow long-side swap experiment

## Signal definition
- Input: completed BTCUSDT 5-minute candles aggregated from the committed full-history 1-minute archive.
- Long entry: EMA20 crosses above EMA50.
- Long exit: EMA50 crosses below EMA100 and the completed signal candle is bearish.
- Signal timestamp: the 5-minute candle close. A fill uses the first executable 1-minute open strictly after that timestamp.
- Execution model: this is the previously used perpetual-market adaptation (market fill at the next 1m open with configured slippage), not a literal reproduction of Strategy001's limit-order execution. The source's exact limit price, expiry and non-guaranteed fill rules were not established, so do not describe this result as an exact limit-order backtest.
- The full 1-minute archive seeds the 5-minute EMA state; only events whose true next-minute execution falls inside the OOS window are replayed. This avoids both cold-start indicator bias and training-period trades leaking into OOS.

## Portfolio controls
- G28 replaces only the long-side trend strategy with Sparrow.
- The original short-side signal stream and dynamic-grid sleeve remain enabled.
- Shared account, 1% risk budget, 1x gross leverage cap, taker fees, slippage and historical funding remain shared.
- The first fidelity run does not add a protective stop or take-profit to Sparrow. EMA exit events close Sparrow longs at the next executable 1-minute open.
- A 2x ATR virtual stop distance is used only to size the initial position against the shared risk budget and to calculate R-normalized MAE/MFE. It is not an executable stop and does not cap realized losses at 1%. The 1% setting is therefore a sizing budget, not a guaranteed maximum loss for this stop-free strategy.
- Sparrow positions are not closed by the original 15-minute regime-handoff rule; their exit is the Sparrow EMA event or end-of-data settlement.

## Comparison and acceptance
- G28: Sparrow long + original short + unchanged dynamic grid.
- Compare against G9 and the same frozen shared-account configuration on identical full-history OOS folds.
- Review net return, max drawdown, profit factor, win rate, trade count, fees, slippage, funding, long/short/grid contribution, MAE/MFE, and fold/year consistency.
- Do not accept the replacement based on win rate alone. The key test is whether the replacement improves net portfolio expectancy and drawdown without degrading the profitable short/grid sleeves.
- No live orders are enabled by this experiment.
