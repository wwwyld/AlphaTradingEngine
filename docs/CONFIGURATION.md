# Configuration

## Risk profile
Risk limits are loaded from config/risk.conf or config/<profile>/risk.conf.

## Market data
The executable currently supports file-backed market data for PAPER/replay only.
Copy config/market_data.csv.example to config/market_data.csv.
Columns: symbol,mark_price,funding_rate,timestamp. Timestamp is Unix epoch seconds.
Set ALPHA_MARKET_DATA_FILE to select another CSV path. This is not a live feed.

## Credentials
Binance credentials do not enable trading. The engine rejects live_trade until
production-grade market-data and execution adapters, reconciliation, and explicit
authorization are implemented. Never commit API keys or secrets.
