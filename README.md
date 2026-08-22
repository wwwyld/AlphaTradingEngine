# AlphaTradingEngine

A modular C++ trading engine for Binance USDT-margined futures, supporting strategy execution, risk management, funding rate signals, paper trading, and live execution with safety gates.

## Architecture

```
MarketData → Strategy → Signal → Risk → Execution → Exchange
                ↓           ↓        ↓
            EventBus (publish/subscribe for all events)
```

## Features

- **Strategy framework** — pluggable strategies via `Strategy` base class
- **Funding rate strategy** — mean-reversion on negative funding, carry short on positive funding
- **Risk control layer** — position limits, notional caps, order rate limiting, circuit breaker (consecutive losses / daily loss)
- **Execution engine** — full order state machine (NEW → PARTIALLY_FILLED → FILLED/CANCELED/REJECTED), state persistence with crash recovery
- **Paper trading** — simulated fills with configurable slippage (bps) and taker/maker fees
- **Live execution** — Binance Futures REST API with HMAC-SHA256 signing, idempotency keys, preflight checks
- **User data stream** — WebSocket order updates with auto-reconnect, listenKey rotation, buffered replay during switchover
- **Run modes** — `paper`, `shadow`, `live_readonly`, `live_trade` (write permission gated)
- **Graceful shutdown** — SIGINT/SIGTERM handling
- **Diagnostics** — pre-flight connectivity and permission checks

## Build

### Prerequisites

- CMake ≥ 3.16
- C++17 compiler (GCC ≥ 9, Clang ≥ 10)
- libcurl
- OpenSSL

```bash
# Ubuntu / Debian
sudo apt-get install cmake g++ libcurl4-openssl-dev libssl-dev

# macOS
brew install cmake curl openssl
```

### Compile

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

The executable will be at `build/alpha_trading_engine`.

## Run

```bash
# Paper trading (default, no API key needed)
./build/alpha_trading_engine

# Shadow mode (connects to exchange but does not trade)
./build/alpha_trading_engine --run-mode=shadow

# Live trading (requires API keys, write-enabled)
./build/alpha_trading_engine --run-mode=live_trade

# Diagnostics / pre-flight check
./build/alpha_trading_engine --diagnose

# Custom risk profile (looks for config/<profile>/risk.conf)
./build/alpha_trading_engine --profile=aggressive
```

### Environment Variables

Copy `.env.example` to `.env` and fill in your credentials:

```bash
cp .env.example .env
# Edit .env with your Binance API key and secret
export $(cat .env | xargs)
```

| Variable | Required | Description |
|---|---|---|
| `BINANCE_API_KEY` | live modes only | Binance Futures API key |
| `BINANCE_API_SECRET` | live modes only | Binance Futures API secret |

## Run Modes

| Mode | Connects to Exchange | Can Place Orders | Use Case |
|---|---|---|---|
| `paper` | No (simulated) | No (simulated fills) | Strategy development, backtesting |
| `shadow` | Yes (read-only) | No | Validate signals against live market |
| `live_readonly` | Yes | No | Monitor account, stream data |
| `live_trade` | Yes | Yes | Actual trading (with safety gates) |

## Configuration

### Risk Config (`config/risk.conf`)

```ini
max_abs_position_qty=0.01    # Max absolute position size
max_order_notional=200.0      # Max notional per order (USDT)
max_orders_per_minute=3        # Order rate limit
max_consecutive_losses=2       # Circuit breaker: consecutive losses
max_daily_loss=60.0            # Circuit breaker: daily loss (USDT)
```

Per-profile overrides: `config/<profile>/risk.conf`

### Paper Trading Config

Slippage and fees are configured in code via `PaperConfig` (defaults: 5bps slippage, 4bps taker fee, 2bps maker fee).

## Testing

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j$(nproc)
cd build && ctest --output-on-failure
```

14 unit tests covering:
- RiskManager (limits, rate limiting, circuit breaker, reset)
- Execution (state machine, persistence/recovery, cancel/reject, reconciliation)
- FundingRateStrategy (signal generation)
- Signer & SimpleJson
- WebSocket idempotent replay, listenKey rotation, buffered replay
- Exchange report parsing
- RiskConfigLoader (file & profile)
- RunMode & TradePermissionGate
- ErrorModel formatting
- PaperExecution (slippage, fees, invalid inputs)
- ShutdownHandler

## Project Structure

```
├── app/                    # Main entry point
│   └── main.cpp
├── config/                 # Configuration files
│   └── risk.conf
├── docs/                   # Documentation & improvement roadmap
├── include/                # Public headers
│   ├── core/               # Engine core (Engine, Execution, Risk, EventBus, ...)
│   ├── exchange/           # Exchange adapters (FuturesAPI, BinanceUserStream, WebSocket)
│   ├── strategies/         # Trading strategies
│   └── utils/              # Utilities (HttpClient, Signer, SimpleJson, Logger)
├── src/                    # Implementation
│   ├── core/
│   ├── exchange/
│   ├── strategies/
│   └── utils/
├── tests/                  # Unit tests
│   └── core_tests.cpp
├── CMakeLists.txt
├── Dockerfile
├── .env.example
└── README.md
```

## Docker

```bash
# Build
docker build -t alpha-trading-engine .

# Run paper trading
docker run --rm alpha-trading-engine

# Run with API keys
docker run --rm --env-file .env alpha-trading-engine --run-mode=live_readonly
```

## Safety

- **API keys** are read from environment variables only — never hardcoded
- **Live trading** requires explicit `--run-mode=live_trade`; all other modes block writes
- **Pre-flight checks** verify connectivity, credentials, and permissions before any live order
- **Circuit breaker** halts trading on consecutive losses or daily loss threshold
- **Idempotency keys** prevent duplicate orders on retry
- **State persistence** allows crash recovery without losing open orders

## Status

Core engine v0.2 — paper trading, risk management, execution state machine, live execution with safety gates, and WebSocket user stream all operational.

## Disclaimer

For research and educational purposes only. Trading futures involves substantial risk of loss. Past performance does not guarantee future results.
