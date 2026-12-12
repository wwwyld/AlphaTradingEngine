# Configuration

## Configuration directory
Set ALPHA_CONFIG_DIR to select the configuration root. The default is config/.
Risk and strategy profile files are read from <root>/<profile>/ when present, otherwise
from the root directory.

## Risk profile
Risk limits are loaded from risk.conf. Unknown keys, malformed values, and non-positive
limits fail configuration loading.

## Strategy profile
Funding-rate parameters are loaded from strategy.conf:
- funding_rate_trigger
- default_order_qty
- momentum_filter

## Market data
The executable currently supports file-backed market data for PAPER/replay only.
Copy market_data.csv.example to market_data.csv under the configuration root.
Columns: symbol,mark_price,funding_rate,timestamp. Timestamp is Unix epoch seconds.
Set ALPHA_MARKET_DATA_FILE to select another CSV path. This is not a live feed.

## Runtime state
Set ALPHA_EXECUTION_STATE_FILE to select the local order-state persistence file.
The default is runtime/execution_state.csv.

## Credentials
Binance credentials do not enable trading. The engine rejects live_trade until
production-grade market-data and execution adapters, reconciliation, and explicit
authorization are implemented. Never commit API keys or secrets.
