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
 MODE -->|paper| IFACE[IExecutionGateway]
 IFACE --> PAPER[PaperExecutionGateway]
 PAPER --> STATE[Execution order state]
 MODE -->|shadow / readonly| OBS[Observe only]
 MODE -->|live_trade| DENY[Fail-closed rejection]
 ENG <--> BUS[EventBus]
 EX[Binance REST / User Stream] -. isolated diagnostics; no engine order route .-> ENG
```

## Dependency rules
- Engine consumes observations through IMarketDataSource and order operations through
  IExecutionGateway; both are replaceable interfaces.
- Strategies consume MarketData and produce Signal; they never call exchange APIs.
- Risk evaluation precedes execution.
- PAPER uses PaperExecutionGateway and local simulation only.
- SHADOW and LIVE_READONLY observe signals without order submission.
- The engine rejects a gateway marked live in non-live modes.
- LIVE_TRADE is fail-closed until production market data, a live gateway, account
  reconciliation, and explicit authorization have been implemented and tested.
- Binance REST and user-stream types are not dependencies of the orchestration loop.

## Limitations
CSV is a deterministic replay source, not a real-time feed. The current execution
gateway is paper-only. No production live execution implementation is provided.
