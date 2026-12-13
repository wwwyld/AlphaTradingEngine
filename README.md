# AlphaTradingEngine

[![CI](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/ci.yml/badge.svg)](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/ci.yml)
[![Security](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/security.yml/badge.svg)](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/security.yml)

A modular C++17 trading-engine research project. It contains strategy, risk, execution,
account, exchange connectivity, research, and simulation components.

> **Under development; not approved for production trading.** The engine supports a 100 USDT paper account, live public Binance 15m/1h/4h market data in PAPER mode, 1% equity risk sizing, a 1x exposure cap, modeled fees/slippage, funding cashflows, persisted daily risk state and protective-stop exits. LIVE_TRADE is rejected. Do not use real funds. A 24-hour soak on the user's own host and final crash-window reconciliation tests remain before routine paper operation.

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

# Live public Binance market data, simulated orders only
./build/binance_trader --market-source=binance-mtf --run-mode=paper

# Observe signals without simulated orders
./build/binance_trader --market-source=binance-mtf --run-mode=shadow
```

## 24-hour paper soak\n\nRun live public Binance data with simulated fills for 24 hours, then request a graceful shutdown and write the post-mortem report:\n\n```sh\nDURATION_SECONDS=86400 ./scripts/run-paper-soak.sh\n```\n\nThe script keeps execution, event, risk and circuit-breaker state under `runtime/paper-soak/` and writes the process log under `logs/paper-soak/`.\n\n## Configuration
- Risk: config/risk.conf or config/<profile>/risk.conf.
- Strategy: config/strategy.conf or config/<profile>/strategy.conf.
- Replay input: config/market_data.csv; override with ALPHA_MARKET_DATA_FILE.
- CSV columns: symbol,mark_price,funding_rate,timestamp (Unix epoch seconds).
- Never commit API keys, secrets, or wallet material.

See docs/PAPER_EXECUTION_MODEL.md, docs/REALTIME_MARKET_DATA.md, docs/ARCHITECTURE.md, docs/CONFIGURATION.md, docs/POST_MORTEM.md, docs/DEPLOYMENT.md,
docs/TESTING.md, SECURITY.md, CONTRIBUTING.md, and CHANGELOG.md.

## Run modes
- paper: deterministic local paper execution using CSV replay data, or live public Binance data with --market-source=binance-mtf. No exchange orders are sent.
- shadow: observe signals and risk decisions; no simulated or exchange order writes.
- live_readonly: observe-only mode where supported by the selected market adapter.
- live_trade: fail-closed and disabled until production market-data, execution,
  reconciliation, and authorization components are implemented and independently tested.
