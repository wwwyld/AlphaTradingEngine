# Architecture

## Runtime architecture
```mermaid
flowchart TD
 CSV[CSV / replay data] --> MDS[IMarketDataSource]
 MDS --> ENG[Engine orchestration]
 ENG --> STR[Strategy]
 STR --> SIG[Signal]
 SIG --> RISK[RiskManager]
 RISK --> MODE{Run mode}
 MODE -->|paper| PAPER[Local paper Execution]
 MODE -->|shadow / readonly| OBS[Observe only]
 MODE -->|live_trade| DENY[Fail-closed rejection]
 PAPER --> STATE[Order state and persistence]
 ENG <--> BUS[EventBus]
 EX[Binance REST / User Stream] -. isolated diagnostics .-> ENG
```

## Dependency rules
- Engine consumes market observations through IMarketDataSource.
- Strategies consume MarketData and produce Signal; they never call exchange APIs.
- Risk evaluation precedes execution.
- PAPER uses local simulation only.
- SHADOW and LIVE_READONLY observe signals without order submission.
- LIVE_TRADE is fail-closed until live feed, execution gateway, account reconciliation,
  and explicit authorization have been implemented and tested.
- Binance REST and user-stream classes are not dependencies of the orchestration loop.

## Limitations
CSV is a deterministic replay source, not a real-time feed. Execution remains a local
order-state simulator. A dedicated IExecutionGateway and tested exchange implementation
are required before live execution can be enabled.
