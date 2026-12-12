# Deployment

## PAPER mode
1. Install README dependencies.
2. Configure risk limits in config/risk.conf.
3. Copy config/market_data.csv.example to config/market_data.csv.
4. Build with CMake and run binance_trader --run-mode=paper.

The CSV source is replay/testing data, not a live market feed.

## Other modes
- shadow and live_readonly: signal/risk observation only.
- live_trade: rejected by the engine until production-grade market-data and execution
  adapters, account reconciliation, and explicit authorization are available.

No procedure in this repository currently authorizes real-money trading.
