# Trade episodes and automatic post-mortem

## Purpose

The post-mortem layer turns persisted event evidence into deterministic, reviewable
trade episodes. It does not use an LLM to invent explanations and it does not
change strategy parameters.

## Episode boundary

A strategy BUY/SELL signal with a non-empty `correlationId` starts one episode.
The same correlation ID links the decision to subsequent risk, order, and fill
events. A duplicate signal correlation ID is rejected because it makes the
episode boundary ambiguous.

## Measured facts

- Strategy identity and version from the signal event.
- Requested side, quantity, and signal reference price.
- Valid fills, weighted average fill price, and filled quantity.
- Whether a risk event was recorded.
- Estimated adverse execution slippage:
  `(averageFillPrice - signalReferencePrice) * side * filledQty`,
  where BUY side is +1 and SELL side is -1.
- Markout estimate from average fill price to the latest later market tick for
  the same symbol:
  `(latestMarkPrice - averageFillPrice) * side * filledQty`.

## Outcome categories

- `REJECTED`: an explicit `RISK_REJECT` decision was recorded and no valid fill.
- Other risk events (for example `OBSERVE_ONLY`) are evidence, but are not mislabeled as risk rejections.
- `UNFILLED`: no valid fill evidence.
- `INSUFFICIENT_DATA`: a fill exists but no valid later market tick exists.
- `POSITIVE_MARKOUT`, `NEGATIVE_MARKOUT`, `FLAT_MARKOUT`: markout sign at
  the latest later tick in the journal.

## Important interpretation

Markout is not realized PnL. It is a replay-window estimate and depends on how
much later market data is present in the journal. The report does not currently
model fees, funding payments, spread, market impact, liquidation, margin, or
position-level close/open accounting. It cannot prove that a strategy is
profitable or identify causal root cause by itself.

A negative markout is an observed adverse price movement after entry, not proof
that the strategy logic was defective. Slippage is a separate execution-quality
estimate. Both may contribute to the same outcome.

## Automatic report

At the end of every Engine run, including early exits, the Engine reads the
event journal and writes a text report to
`ALPHA_POST_MORTEM_REPORT_FILE` (default
`runtime/post_mortem/latest.txt`).

The report is overwritten on each run. The source event journal remains the
append-only evidence source.

## Next work

1. Add holding-period horizons (for example 1m/5m/30m) instead of only latest tick.
2. Add fee/funding and exchange fill reconciliation.
3. Build attribution using explicit evidence categories, confidence, and unknown.
4. Run walk-forward experiments on candidate changes.
5. Require out-of-sample acceptance and explicit approval before promotion.
