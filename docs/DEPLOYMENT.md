# Build and Deployment Guide

This guide documents a reproducible local build. It does **not** authorize production trading.

## Supported baseline

- Ubuntu 22.04/24.04 or Debian-based Linux
- CMake 3.16+
- GCC 9+ or Clang 10+ with C++17 support
- libcurl and OpenSSL development packages
- Git

Windows with Visual Studio 2019/2022 and vcpkg is also documented below, but Linux is the CI-validated baseline.

## 1. Install dependencies (Ubuntu/Debian)

```bash
sudo apt-get update
sudo apt-get install -y git cmake build-essential libcurl4-openssl-dev libssl-dev
```

Check tools:

```bash
git --version
cmake --version
g++ --version
```

## 2. Get the source

```bash
git clone https://github.com/yuanlongdong/AlphaTradingEngine.git
cd AlphaTradingEngine
```

For a reproducible checkout, use a release tag rather than an unpinned branch:

```bash
git checkout v0.1.0
```

## 3. Configure and build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel
```

The executable is generated at `build/binance_trader`.

## 4. Run tests

```bash
ctest --test-dir build --output-on-failure
```

Do not proceed if any test fails.

## 5. Configure and run paper/demo mode

The process reads Binance credentials from environment variables. For paper/demo mode, leave them unset. Review `config/risk.conf` and launch from the repository root:

```bash
./build/binance_trader --run-mode=paper --profile=default
```

Supported CLI values are `paper`, `shadow`, `live_readonly`, and `live_trade`. Mode parsing is not a guarantee that the underlying mode is production-ready. **Do not use `live_trade` with real funds.** The current engine run loop uses hard-coded demonstration market observations.

## 6. Windows build (Visual Studio + vcpkg)

Install Visual Studio with the Desktop development with C++ workload, Git, CMake, and vcpkg. Set `VCPKG_ROOT` to the vcpkg directory, then run in PowerShell:

```powershell
vcpkg install curl openssl
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DBUILD_TESTING=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The Windows instructions are provided as a build path; they are not yet validated by the repository's CI matrix.

## 7. Clean rebuild

Linux:

```bash
rm -rf build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

PowerShell:

```powershell
Remove-Item -Recurse -Force build
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

## Troubleshooting

- **CURL not found:** install `libcurl4-openssl-dev` (Linux) or `vcpkg install curl` (Windows).
- **OpenSSL not found:** install `libssl-dev` (Linux) or `vcpkg install openssl` (Windows).
- **Risk config appears ignored:** launch from the repository root; configuration paths are relative to the current working directory.
- **Tests leave files behind:** remove generated `test_*.csv`, `test_*.conf`, `runtime/`, and `logs/` files before retrying.
- **Network/API failures:** paper/demo mode should be used for local validation. Do not troubleshoot by enabling real trading.

## Deployment boundary

At this stage, deployment means building and running the research/demo executable. There is no production service manager, container image, unattended live deployment, or production trading approval. Those require separate design and review.
