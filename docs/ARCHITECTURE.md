# Architecture

## Current component map

```mermaid
flowchart TD
    MD[Market data inputs / demo ticks] --> ENG[Engine orchestration]
    ENG --> STR[FundingRateStrategy]
    STR --> SIG[Signal]
    SIG --> RM[RiskManager]
    RM --> GATE[TradePermissionGate]
    GATE --> EX[Execution]
    EX --> ORD[Order state and persistence]
    EX --> ACC[AccountEventHandler]
    ACC --> AM[AccountManager / positions / PnL]
    ENG <--> BUS[EventBus]
    ENG <--> API[FuturesAPI]
    API <--> REST[Binance Futures REST]
    ENG <--> WS[BinanceUserStream]
    WS --> EX
    RP[ResearchPipeline / BacktestEngine] --> STR
    SIM[Simulation / Agent components]
```

> This diagram describes the current repository structure and intended relationships, not a claim that every path is production-complete. In particular, the current `Engine::run()` uses fixed demonstration price/funding arrays. The live-trading path is not safe for real funds.

## Main modules

| Module | Responsibility |
|---|---|
| `core` | Engine orchestration, events, run modes, risk decisions, metrics, diagnostics |
| `exchange` | Binance Futures REST API, WebSocket transport, user-data stream |
| `strategies` | Convert market observations into trading signals |
| `execution` | Order request/state handling and exchange execution abstractions |
| `account` | Fill-driven account, position, equity, and PnL updates |
| `research` | Backtest, factor evaluation, portfolio allocation, walk-forward evaluation |
| `organization` | Agent registry and task scheduling |
| `simulation` | Agent and market simulation components |

## Current data flow

1. The engine obtains a market observation (currently demonstration data in the main run loop).
2. A strategy may produce a `Signal`.
3. `RiskManager` evaluates the signal against configured limits.
4. `TradePermissionGate` checks whether the selected run mode permits write operations.
5. `Execution` records the local order and emits events.
6. In live mode, the current engine code calls the Binance order endpoint; this path requires further safety work before any real-money use.
7. User-stream execution reports are parsed and reconciled into local execution state.
8. Fill events can be consumed by account components to update positions and PnL.

## Build boundaries

CMake builds all files under `src/` into the `alpha_core` static library. The `app/main.cpp` entry point links that library. Each test executable links the same library, reducing divergence between tested and application code.

## Important architectural gaps

- Replace fixed demo ticks with explicit market-data source interfaces and prevent demo data from reaching live order submission.
- Make order identity and exchange/local order mapping explicit.
- Persist fill-level identifiers and enforce idempotency across process restarts.
- Define event ordering, threading, backpressure, and subscriber lifetime contracts.
- Separate paper, backtest, shadow, read-only, and live execution implementations.
- Make account/position reconciliation a mandatory preflight condition before enabling live writes.
