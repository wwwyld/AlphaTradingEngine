# Configuration

## Risk profile
Risk limits are loaded from config/risk.conf or config/<profile>/risk.conf. An existing
profile file takes precedence; otherwise the root file is used. Unknown keys, malformed
values, and non-positive limits fail configuration loading.

## Strategy profile
Funding-rate parameters are loaded from config/strategy.conf or
config/<profile>/strategy.conf:
- funding_rate_trigger
- default_order_qty
- momentum_filter

## Market data
The executable currently supports file-backed market data for PAPER/replay only.
Copy config/market_data.csv.example to config/market_data.csv.
Columns: symbol,mark_price,funding_rate,timestamp. Timestamp is Unix epoch seconds.
Set ALPHA_MARKET_DATA_FILE to select another CSV path. This is not a live feed.

## Credentials
Binance credentials do not enable trading. The engine rejects live_trade until
production-grade market-data and execution adapters, reconciliation, and explicit
authorization are implemented. Never commit API keys or secrets.
