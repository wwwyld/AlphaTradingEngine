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

## Event evidence and automatic post-mortem
- `ALPHA_EVENT_STORE_FILE` selects the append-only event journal. Default: `runtime/events.journal`.
- `ALPHA_CIRCUIT_BREAKER_STATE_FILE` selects the persistent circuit-breaker journal. Default: `runtime/circuit_breaker.log`.
- `ALPHA_POST_MORTEM_REPORT_FILE` selects the report generated when an Engine run exits. Default: `runtime/post_mortem/latest.txt`.

The post-mortem engine groups signal, risk, order, and fill events by correlation ID.
It computes estimated execution slippage against the signal reference price and
mark-to-market movement from the first fill to the latest later market tick in the
journal. These markout and slippage values are estimates, not exchange-realized PnL.
If the journal does not contain a valid later market tick, the report says that
there is insufficient evidence rather than inventing a result.

See [POST_MORTEM.md](POST_MORTEM.md) for definitions and limitations.
