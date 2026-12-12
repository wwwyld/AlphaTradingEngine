# AlphaTradingEngine

[![CI](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/ci.yml/badge.svg)](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/ci.yml)
[![Security](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/security.yml/badge.svg)](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/security.yml)

A modular C++17 trading-engine research project. It contains strategy, risk, execution,
account, exchange connectivity, research, and simulation components.

> **Under development; not approved for production trading.** The current supported
> runtime uses file-backed replay data in PAPER mode. LIVE_TRADE is rejected by the
> engine. Do not use real funds.

## Requirements
- CMake 3.16+
- C++17 compiler (GCC 9+, Clang 10+, Visual Studio 2019 16.11+)
- libcurl and OpenSSL development packages

## Ubuntu/Debian quick start
```sh
sudo apt-get update
sudo apt-get install -y build-essential cmake git libcurl4-openssl-dev libssl-dev
git clone https://github.com/yuanlongdong/AlphaTradingEngine.git
cd AlphaTradingEngine
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
cp config/market_data.csv.example config/market_data.csv
./build/binance_trader --run-mode=paper
```

## Configuration
- Risk: config/risk.conf or config/<profile>/risk.conf.
- Strategy: config/strategy.conf or config/<profile>/strategy.conf.
- Replay input: config/market_data.csv; override with ALPHA_MARKET_DATA_FILE.
- CSV columns: symbol,mark_price,funding_rate,timestamp (Unix epoch seconds).
- Never commit API keys, secrets, or wallet material.

See docs/ARCHITECTURE.md, docs/CONFIGURATION.md, docs/POST_MORTEM.md, docs/DEPLOYMENT.md,
docs/TESTING.md, SECURITY.md, CONTRIBUTING.md, and CHANGELOG.md.

## Run modes
- paper: deterministic local paper execution using CSV replay data.
- shadow / live_readonly: observe signals and risk decisions; no order writes.
- live_trade: fail-closed and disabled until production market-data, execution,
  reconciliation, and authorization components are implemented and independently tested.


## Local read-only dashboard API

The CLI starts a loopback-only status endpoint at
`http://127.0.0.1:8080/api/v1/system/status`. It exposes only engine status;
it does not accept orders or modify trading state. CSV replay runs on the
EngineHost worker. When replay completes, the status endpoint remains available
until the process receives Ctrl+C.

For local frontend development, set `VITE_API_BASE_URL=http://127.0.0.1:8080`
in `web/.env.local`, then run the frontend with `npm run dev` from `web/`.
The local Vite origin is included in the endpoint's CORS allow-list.

See [docs/CONTROL_PLANE.md](docs/CONTROL_PLANE.md) and
[docs/WEB_API_CONTRACT.md](docs/WEB_API_CONTRACT.md). The current listener is
loopback-only and has no TLS/authentication; do not expose it to the internet.

The same CLI process also exposes a read-only WebSocket event stream at
\`ws://127.0.0.1:8081/api/v1/events\`. The EventBus callback only enqueues a
bounded event copy; serialization and network writes happen on dedicated
transport threads. Slow clients are disconnected when their bounded queue is
full. The event journal remains the source for historical reconstruction.
Both local endpoints are loopback-only and have no TLS/authentication; do not
expose them to the public internet.
