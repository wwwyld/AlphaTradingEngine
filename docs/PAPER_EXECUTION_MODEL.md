# Paper execution costs and account recovery

The default paper execution gateway models taker costs using a 0.04% fee rate and 2 basis points of adverse slippage per fill. Buy fills are adjusted upward; sell fills are adjusted downward. The fee is calculated from the adjusted fill notional and attached to the TRADE event.

The account ledger deducts the fee from cash and reports net PnL after cumulative fees. Event journal schema V2 stores the fee amount; the reader remains compatible with V1 records, which are interpreted as fee-free historical events. Funding payments are also accrued at the exchange-reported nextFundingTime boundary using the last funding rate and current signed position notional. Positive rates debit longs and credit shorts; negative rates reverse the cashflow. Funding cashflows are persisted as FUNDING events and included in account equity, net PnL and daily risk PnL. On the first run with no prior funding checkpoint, the engine records the currently reported nextFundingTime as a baseline and does not charge a retroactive funding period. Subsequent changes to nextFundingTime settle the prior period; the checkpoint is replayed after restart to prevent double charging.

On startup, Engine replays persisted TRADE events into the 100 USDT account ledger and replays MARKET events for the latest mark-to-market value. It compares the reconstructed BTCUSDT position with the separately persisted execution position. A mismatch, unresolved pending order, or open position without a valid protective stop blocks the engine rather than guessing which state is correct.

Execution and risk state files are written atomically. Protective stops are persisted with the execution position and checked against every incoming mark price. When crossed, the engine submits a simulated close and applies the paper fee/slippage model. SIGINT and SIGTERM request a graceful shutdown and write a post-mortem report.

This recovery check detects position divergence, but it is not a substitute for a transactional database or a full reconciliation protocol. A process crash between writing execution state and appending the corresponding event can still require manual recovery. Daily risk state is persisted and rebuilt from the current UTC day's journaled trade/funding cashflows on startup, closing the crash window between event append and risk-state write. A persistent circuit-breaker halt still requires explicit operator recovery.

## Live-market PAPER command

    ./build/binance_trader --market-source=binance-mtf --run-mode=paper

This consumes live public Binance USD-M Futures market data but sends no exchange orders. Fills are simulated with the configured fee/slippage model. Use SHADOW first to observe signals without simulated orders:

    ./build/binance_trader --market-source=binance-mtf --run-mode=shadow

## 24-hour soak script

    DURATION_SECONDS=86400 bash scripts/run-paper-soak.sh

The script creates isolated execution, event, risk and circuit-breaker state files under runtime/paper-soak, writes a log under logs/paper-soak, sends SIGINT after the requested duration, and requires a post-mortem report before it treats the run as complete.

The engine remains under development and is not approved for production or real-money trading.
