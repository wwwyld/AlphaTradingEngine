# Position Profit Manager (research baseline)

## Purpose

Provide a deterministic, strategy-independent position-management component for PAPER/backtest research. It waits until estimated net unrealized PnL reaches a configured R-multiple, then ratchets a trailing protective stop in the favorable direction.

## Baseline parameters

- Net-profit activation: 0.5R.
- Trailing distance: 0.5R.
- Minimum locked-profit floor: 0.05R after estimated costs.

These are experimental starting values, not optimized parameters and not evidence of profitability.

## Accounting convention

`netUnrealizedPnl = directionalGrossPnl - entryFeesPaid - estimatedExitFees - estimatedExitSlippage + fundingCashImpact`

Positive fundingCashImpact means funding received; negative means funding paid. The caller must not double-count slippage already embedded in its mark/fill convention. The exit-fee and slippage values are estimates and must be refreshed as execution conditions change.

## Risk behavior

- The original initial stop remains active before and after trailing activation.
- Trailing activation is based on estimated net PnL, not raw price movement.
- Once active, the stop only ratchets favorably.
- A stop trigger requests an exit; it does not guarantee the fill price or a positive realized result. Gaps, spread, fees, latency, partial fills, and liquidity can cause realized PnL to differ from the trigger estimate.
- No martingale, unlimited averaging down, or leverage increase is introduced.
- This component does not submit orders and is not connected to LIVE execution.

## Validation boundary

Unit tests establish deterministic arithmetic, direction symmetry, monotonic stop movement, initial-stop precedence, cost-aware activation, and checkpoint round-trip. They do not establish strategy profitability. The next research gate is an identical-data, identical-cost, out-of-sample comparison against the existing fixed stop/target behavior before any PAPER session integration.
