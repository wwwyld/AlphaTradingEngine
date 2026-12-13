# Paper execution costs and account recovery

The default paper execution gateway models taker costs using a 0.04% fee rate and 2 basis points of adverse slippage per fill. Buy fills are adjusted upward; sell fills are adjusted downward. The fee is calculated from the adjusted fill notional and attached to the TRADE event.

The account ledger deducts the fee from cash and reports net PnL after cumulative fees. Event journal schema V2 stores the fee amount; the reader remains compatible with V1 records, which are interpreted as fee-free historical events.

On startup, Engine replays persisted TRADE events into the 100 USDT account ledger and replays MARKET events for the latest mark-to-market value. It compares the reconstructed BTCUSDT position with the separately persisted execution position. A mismatch blocks the engine rather than guessing which state is correct.

This recovery check detects position divergence, but it is not a substitute for a transactional database or a full reconciliation protocol. A process crash between writing execution state and appending the corresponding event can still require manual recovery. The engine remains under development and must complete restart fault-injection and soak tests before live-market PAPER mode is enabled.
