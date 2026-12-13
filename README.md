# AlphaTradingEngine

[![CI](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/ci.yml/badge.svg)](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/ci.yml)
[![Security](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/security.yml/badge.svg)](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/security.yml)

A modular C++17 trading-engine research project. It contains strategy, risk, execution,
account, exchange connectivity, research, and simulation components.

> **Under development; not approved for production trading.** The current supported
> runtime uses file-backed replay data in PAPER mode with a 100 USDT starting paper
> balance. LIVE_TRADE is rejected by the engine. Do not use real funds. The current
> 15m/1h/4h strategy and equity-aware risk sizing are under validation; live-market PAPER execution remains blocked pending fee/slippage, account-ledger and recovery tests.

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

See docs/PAPER_EXECUTION_MODEL.md, docs/REALTIME_MARKET_DATA.md, docs/ARCHITECTURE.md, docs/CONFIGURATION.md, docs/POST_MORTEM.md, docs/DEPLOYMENT.md,
docs/TESTING.md, SECURITY.md, CONTRIBUTING.md, and CHANGELOG.md.

## Run modes
- paper: deterministic local paper execution using CSV replay data.
- shadow / live_readonly: observe signals and risk decisions; no order writes.
- live_trade: fail-closed and disabled until production market-data, execution,
  reconciliation, and authorization components are implemented and independently tested.
