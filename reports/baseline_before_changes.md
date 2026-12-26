# T0 — G26/G28 baseline freeze

## Provenance

- Repository: wwwyld/AlphaTradingEngine
- Experiment branch: feat/g26-recursive-ab-duel
- Backtest commit: 2361f14f3126150b51e1071c823171ae48b8615a
- Current G26 branch head at audit start: 743c4d59153e8ddb61737f95c7700e88c7ed4dc8 (one documentation-only commit ahead of the backtest commit).
- GitHub Actions run: https://github.com/wwwyld/AlphaTradingEngine/actions/runs/51613434899 — completed, success.
- Artifact: btcusdt-trailing-threshold-2r-report, ID 17779900503, SHA-256 01bb25e7a5d8d7ad659d2b6072a827c567d29121392371a94d95f0f25e598b60.

## Reproduction commands

The successful workflow ran:

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --parallel 2
    ctest --test-dir build --output-on-failure
    python3 scripts/prepare_btcusdt_history.py
    python3 scripts/prepare_btcusdt_sentiment_factors.py
    START_MS=$(python3 -c 'import json; print(json.load(open("data/historical/binance_um/BTCUSDT/derived-manifest.json"))["first_open_time_ms"])')
    CACHE_DIR=data/historical/binance_um/BTCUSDT
    ./build/binance_trader --shared-portfolio-tournament --start-ms="$START_MS" --cache-dir="$CACHE_DIR"

The workflow also enforced byte-for-byte parity of the reconstructed G26 trade and fold ledgers against the pinned historical G26 artifact before uploading the report.

## Backtest window and contract

- Instrument: BTCUSDT perpetual.
- Initial equity: 10,000 USDT.
- Walk-forward: 30 OOS folds, continuous shared-portfolio execution.
- OOS interval: 2024-05-29 00:00:00 UTC through 2026-11-14 23:59:59.999 UTC.
- Local input archives begin in 2023-12; the OOS interval above is the actual scored interval.
- Fees, adverse entry/exit slippage and historical funding cash flows are included in the committed trade ledger.
- G26 and G28 each have 1,143 closed trades.

## Frozen baseline metrics

| Metric | G26 | G28 |
|---|---:|---:|
| Ending equity (USDT) | 8,608.3452 | 8,663.8376 |
| Net return | -13.9165% | -13.3616% |
| Engine max drawdown | 34.1147% | 34.0688% |
| Profit factor | 0.94949 | 0.95140 |
| Closed trades | 1,143 | 1,143 |
| Win rate | 30.2712% | 30.2712% |
| Fees (USDT) | 3,961.5699 | 3,960.3290 |
| Slippage (USDT) | 1,584.6281 | 1,584.1318 |
| Funding net (USDT) | -44.8840 | -49.9223 |

G28 versus G26: +55.4924 USDT ending equity, while both profit factors remain below 1.0. This is a small relative improvement, not evidence of a profitable strategy.

## Integrity notes

- Trade CSV exposes gross PnL, fees, funding, entry slippage, exit slippage, total slippage and net PnL per trade.
- Fold CSV exposes fold boundaries, trade count, fees, slippage, funding and closed-trade net PnL.
- Engine-reported max drawdown is retained as the authoritative baseline. T1 separately reports a closed-trade-equity drawdown proxy; it must not be compared as if it were mark-to-market drawdown.
- G26/G28 source is present; MISSING_SOURCE.md is not applicable.
- No strategy parameters or signals are changed by T0/T1.

## Acceptance status

T0 evidence is frozen from the successful Actions artifact. Reproduction from a fresh checkout is a separate verification; this report does not claim a new local build was run in this environment.

Audit automation: the T1 ledger repricing script is wired into the matrix workflow on this branch; this push requests a fresh full run and report artifact.

## Funding timestamp precision limitation discovered during source audit

- Historical funding rates are sourced from the committed Binance USD-M funding archives.
- The normalized archive preserves the exchange funding timestamp and records a mark-price source timestamp, but the C++ loader currently floors each funding timestamp to its containing 1m candle open before passing it to the execution engine.
- The mark used is the containing minute's mark-price candle OPEN, not the exact instantaneous mark at the exchange settlement timestamp. It is therefore a minute-resolution proxy.
- Because funding is processed at the minute open before regime transitions, exits and new entries, a position opened or closed during that settlement minute can be charged or omitted incorrectly. This timing approximation must be resolved or bounded before claiming exact historical funding accounting.
- The baseline parity test proves reproducibility of the existing model; it does not prove the funding timing proxy is economically exact.
