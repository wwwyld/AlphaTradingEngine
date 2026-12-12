# Testing and Continuous Integration

## Local test workflow

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

CTest currently registers the following buildable executables:

- `core_tests`
- `ai_foundation_tests`
- `account_tests`
- `execution_tests`

Run a focused test:

```bash
ctest --test-dir build -R execution_tests --output-on-failure
```

## Sanitizers (GCC/Clang)

```bash
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON -DALPHA_ENABLE_SANITIZERS=ON
cmake --build build-asan --parallel
ctest --test-dir build-asan --output-on-failure
```

## CI workflows

- `ci.yml`: configures, builds, and runs the complete CTest suite on pushes and pull requests.
- `security.yml`: runs CodeQL and secret scanning.
- `release.yml`: builds a versioned Linux archive when a `v*.*.*` tag is pushed.

A green workflow means the checked build and tests passed on that runner. It does not establish strategy profitability, exchange correctness under all network conditions, or production safety.

## Test quality expectations

Add tests for normal behavior and negative paths. For execution/risk changes, include duplicate messages, partial fills, invalid transitions, timeouts, restart/reconciliation, and limit-boundary tests where applicable. Avoid tests that depend on live exchange credentials or live market conditions.

## Known limitations

Some tests create local CSV/log/config fixtures. Test isolation and cleanup should continue to improve. The experimental `tests/trend_strategy_tests.cpp` is not registered yet because its corresponding strategy source includes the missing `research/PortfolioBacktestEngine.h` / `BacktestSignal` definitions. That incomplete feature is deliberately excluded from the supported build until its dependency is restored. The current suite is a baseline, not exhaustive coverage; integration, stress, fault-injection, and deterministic market replay tests remain future work.
