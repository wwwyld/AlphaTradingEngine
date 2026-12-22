# G14: Isolated short-breakout validation

This is an additive experiment. It does not replace or delete G0-G13.

## Hypothesis
The existing multi-direction matrix is dragged down by long entries and unnecessary grid activity. A narrower candidate may be more robust if it only takes bearish breakouts while the causal regime classifier says Downtrend.

## Frozen rules
- Decision timeframes: 4h + 1h + 15m.
- Execution timeframe: 1m.
- Signal: existing BreakoutOnly trend entry mode.
- Direction: short only.
- Regime gate: classifier must report Downtrend; the existing decision-matrix allowEntry gate remains active.
- Longs: no entries.
- Range entries: no entries.
- Grid: disabled.
- Initial equity: 10,000 USDT.
- Per-trade risk cap: 1%.
- Gross leverage cap: 1x.
- Taker fee: 0.05%.
- Slippage: 2 bps.
- Funding: local historical funding events.
- Warm-up/training: six months; OOS: up to 30 consecutive 30-day folds.
- Historical market data: committed local cache only; no historical candle downloads during the backtest.
- Live order submission: disabled.

## Comparison
G14 is compared against the already-existing G0-G13 groups on the same OOS window and shared execution model. Prior groups and artifacts are preserved.

## Acceptance
A positive total return alone is insufficient. Review net return after all costs, profit factor, max drawdown, fold/month/year consistency, trade count, and robustness under higher fee/slippage assumptions. Do not tune G14 using its OOS outcomes and then call the same period independent validation.
