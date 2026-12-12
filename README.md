# AlphaTradingEngine

[![CI](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/ci.yml/badge.svg)](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/ci.yml)
[![Security](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/security.yml/badge.svg)](https://github.com/yuanlongdong/AlphaTradingEngine/actions/workflows/security.yml)

A modular C++17 trading-engine research project for Binance USDⓈ-M Futures. The repository contains strategy, risk, execution, account, exchange-connectivity, research, and simulation components.

> **Status: under development. Not approved for production trading.**
> The current engine still contains demonstration/simulated market data in its run loop. Do not use `live_trade` with real funds. The documentation and CI workflows are engineering foundations, not a certification of trading safety.

## What is in the repository

- **Core:** engine orchestration, events, run modes, diagnostics, metrics.
- **Exchange:** Binance Futures REST/WebSocket adapters and user-data stream handling.
- **Strategy:** funding-rate and research strategy components.
- **Risk:** position/order limits and loss circuit breakers.
- **Execution:** order lifecycle, fill processing, persistence, and reconciliation.
- **Account:** positions, cash, equity, and PnL bookkeeping.
- **Research/simulation:** backtest, factor, portfolio, walk-forward, and agent simulation components.

See [architecture](docs/ARCHITECTURE.md) for the component view and data flow.

## Requirements

- CMake 3.16 or newer
- A C++17 compiler (GCC 9+, Clang 10+, or Visual Studio 2019 16.11+)
- libcurl development package
- OpenSSL development package
- Git

## Quick start (Ubuntu/Debian)

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake git libcurl4-openssl-dev libssl-dev
git clone https://github.com/yuanlongdong/AlphaTradingEngine.git
cd AlphaTradingEngine
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Run the local paper/demo workflow:

```bash
./build/binance_trader --run-mode=paper --profile=default
```

The executable expects to be launched from the repository root so that relative paths such as `config/risk.conf` resolve as documented.

## Windows (Visual Studio + vcpkg)

Install Visual Studio 2019/2022 with the Desktop development with C++ workload, CMake, Git, and vcpkg. From PowerShell:

```powershell
vcpkg install curl openssl
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DBUILD_TESTING=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

If vcpkg is not installed at `VCPKG_ROOT`, set that environment variable to its installation directory first.

## Configuration

1. Copy `.env.example` to `.env` for local reference; export the variables in your shell before starting the application. The application reads `BINANCE_API_KEY` and `BINANCE_API_SECRET` from its process environment.
2. Review `config/risk.conf` before running. Profile-specific settings can be placed in `config/<profile>/risk.conf`.
3. Never commit `.env`, API keys, secrets, wallet material, or account exports.

The sample environment file contains empty placeholders only. Paper/demo mode should be used without exchange credentials. See [environment configuration](docs/CONFIGURATION.md).

## Tests

```bash
ctest --test-dir build --output-on-failure
```

All currently buildable test executables are registered with CTest. The experimental trend-strategy test is temporarily excluded because its source depends on a missing header/type; see [testing notes](docs/TESTING.md). For memory/undefined-behavior checks on GCC or Clang:

```bash
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON -DALPHA_ENABLE_SANITIZERS=ON
cmake --build build-asan --parallel
ctest --test-dir build-asan --output-on-failure
```

## Documentation

- [Architecture](docs/ARCHITECTURE.md)
- [Build and deployment](docs/DEPLOYMENT.md)
- [Environment and configuration](docs/CONFIGURATION.md)
- [Testing and CI](docs/TESTING.md)
- [Security policy](SECURITY.md)
- [Contributing and versioning](CONTRIBUTING.md)
- [Changelog](CHANGELOG.md)

## Run modes

The command-line parser recognizes `paper`, `shadow`, `live_readonly`, and `live_trade`. Recognition does not imply that every mode is production-ready. In particular, **do not enable `live_trade`** until the live market-data path, order gateway, risk controls, recovery, and operational safeguards have been independently implemented and tested.

## License

No license has been declared yet. All rights remain with the repository owner unless a license file is added. Do not assume the code is open source or permitted for redistribution.
