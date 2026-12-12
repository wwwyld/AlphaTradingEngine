# Evolution Engine: implementation status

This document records what is implemented in the current branch and what is not.
It is deliberately separate from the target architecture in
`EVOLUTION_ENGINE_DESIGN.md`.

## Implemented foundation

### 1. Event identity and provenance
- `Event` retains its original aggregate fields and appends `eventId`,
  `correlationId`, `schemaVersion`, `source`, `strategyId`, and
  `strategyVersion`.
- `makeEventId()` creates a process-local sortable identifier. A distributed
  deployment must replace this with a globally unique ID provider.
- `EventBus` fills missing event and correlation IDs before dispatch.
- A strategy can expose its ID and version. The funding-rate strategy currently
  reports `FundingRateStrategy` / `1.0.0`.
- Engine signal, risk, order, and fill events share a correlation ID so a
  strategy decision can be traced through the paper order lifecycle.

### 2. Append-only event evidence
- `IEventStore` defines append and replay operations.
- `FileEventStore` stores versioned records in an append-only journal.
- `EventBus` writes to the configured event store before invoking observers.
  If persistence fails, observer dispatch stops and the exception propagates;
  the engine must not continue as if evidence had been captured.
- Startup rejects malformed records and duplicate event IDs.

Configuration:
- `ALPHA_EVENT_STORE_FILE`, default `runtime/events.journal`.

### 3. Persistent circuit breaker
- `CircuitBreaker` latches a halt with incident ID and reason.
- The state is stored in an append-only journal and restored on process restart.
- A malformed or incomplete existing journal rejects startup rather than
  silently resetting to NORMAL.
- The Engine checks the persisted halt before starting the data source.
- When the current risk manager halts, Engine persists the incident and stops
  processing further ticks.
- Recovery requires an `IRecoveryAuthorizationVerifier` implementation and a
  signed `RecoveryAuthorization`. The Engine does not currently inject a
  production verifier, so automatic recovery is intentionally unavailable.

Configuration:
- `ALPHA_CIRCUIT_BREAKER_STATE_FILE`, default
  `runtime/circuit_breaker.log`.

## Current safety limitations

These journals are a first local, single-process implementation, not a
multi-host consensus or transactional database:
- Only one Engine process may write a given event/circuit-breaker journal.
  Cross-process file locking is not implemented.
- C++ stream flush is used; explicit OS-level fsync/FlushFileBuffers and
  power-loss durability guarantees are not yet implemented.
- The event ID generator is process-local; it is not a distributed ID service.
- There is no full exchange/account snapshot reconciliation in this module.
- Event records are not yet sufficient to reconstruct every account ledger
  detail, fee, funding payment, or perpetual margin state.
- A deterministic TradeEpisode builder and PostMortemEngine now group strategy
  decisions with risk/order/fill evidence, estimate adverse slippage, and calculate
  markout against the latest later recorded market tick.
- Engine writes a post-mortem text report after each run, including early exits.
- Automated root-cause attribution beyond these observable facts, experiment
  runner, candidate registry, and strategy promotion workflow are not implemented.
- A signed recovery verifier and operator approval workflow are required before
  recovery can be enabled. Do not delete the halt journal to bypass this gate.

## Tests added

- Circuit breaker latch, restart recovery, invalid authorization, corrupt
  journal rejection, and event ID compatibility.
- Event journal append/replay, duplicate rejection, corrupt journal rejection,
  and persistence-before-observer dispatch.

The CI workflow is the authoritative compile/test result. Do not treat a commit
as validated until the workflow for that exact commit has completed successfully.
