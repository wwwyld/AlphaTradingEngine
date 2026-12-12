# Evolution Engine Design

Status: target architecture; the event journal, event provenance, and persistent circuit-breaker foundation are now partially implemented. See `EVOLUTION_ENGINE_IMPLEMENTATION.md` for exact scope and limitations.
Target branch: `fix/engine-hardening`
Scope: supervised post-trade analysis, loss attribution, controlled experiments, candidate promotion, and safe recovery.

## 1. Goals and non-goals

### Goals
- Explain each material loss using immutable market, signal, order, fill, position, risk, and fee/funding evidence.
- Distinguish expected statistical losses from strategy degradation, execution defects, data defects, and risk-control failures.
- Pause new risk when configured circuit-breaker conditions are met.
- Turn a diagnosis into a versioned, falsifiable experiment.
- Validate candidate changes out of sample and in paper mode before promotion.
- Preserve reproducibility, auditability, and rollback.

### Non-goals
- An LLM is not the risk authority and cannot directly submit orders, alter account balances, clear a halt, or promote a live strategy.
- A single losing trade does not automatically mean the strategy is defective.
- The first release does not self-edit or compile arbitrary production code.
- This design does not claim that backtest or paper results guarantee future profitability.

## 2. Placement and dependency direction

Evolution Engine is a supervisory subsystem beside the trading engine, not inside the order execution path.

```mermaid
flowchart TD
  subgraph Trading["Trading Engine"]
    MD[Market data] --> ST[Strategy]
    ST --> SG[Signal]
    SG --> RG[Risk gate]
    RG --> EX[Execution gateway]
    EX --> AC[Account and positions]
  end
  Trading -->|domain events + snapshots| ES[Append-only evidence store]
  ES --> PM[Post-mortem and attribution]
  PM --> HG[Hypothesis generator]
  HG --> EM[Experiment manager]
  EM --> VE[Validation engine]
  VE --> CR[Candidate registry]
  CR -->|approved candidate only| SR[Strategy registry]
  CB[Circuit breaker] --> RG
  CB -->|halt state| EM
  VE -->|validation evidence| CB
```

Dependency rules:
- Trading publishes domain events; Evolution consumes them through interfaces.
- Evolution may request a halt through a narrow circuit-breaker control interface.
- Evolution cannot bypass the existing risk manager or trade-permission gate.
- The circuit breaker is deterministic, local, and fail-closed. AI analysis is advisory.
- If Evolution, storage, or an external model is unavailable, trading risk policy remains in force; if required evidence is missing, automated recovery is denied.

## 3. State machines

### 3.1 Trading supervision state

States:
- `NORMAL`: new orders permitted subject to ordinary risk checks.
- `DEGRADED`: warning threshold crossed; stricter risk limits or reduced exposure may apply.
- `HALTED`: no new risk-increasing orders. Risk-reducing actions remain available under explicit policy.
- `RECOVERY_PENDING`: diagnosis and candidate validation are complete; recovery gates are being checked.
- `MANUAL_REVIEW`: unresolved data, execution, account, or risk-integrity incident; operator decision required.

Allowed transitions:
- NORMAL -> DEGRADED: warning threshold or anomaly detected.
- NORMAL/DEGRADED -> HALTED: hard loss, drawdown, data-integrity, execution-integrity, or risk-control threshold.
- HALTED -> MANUAL_REVIEW: evidence incomplete, exchange/account mismatch, unknown order state, or critical incident.
- HALTED -> RECOVERY_PENDING: post-mortem complete and a validated candidate or verified non-strategy fix exists.
- RECOVERY_PENDING -> NORMAL: all configured gates pass and required approval is present.
- Any state -> HALTED: independent circuit breaker.
- MANUAL_REVIEW -> RECOVERY_PENDING/NORMAL only through explicit authorized resolution.

A halt is latched. Time passing, a process restart, or an AI-generated explanation must never clear it.

### 3.2 Experiment state

`CREATED -> BASELINED -> RUNNING -> EVALUATED -> (REJECTED | PAPER_TRIAL | APPROVAL_PENDING | PROMOTED)`

Any experiment can become `ABORTED`. Promotion is impossible unless its source commit, configuration, dataset fingerprint, validation report, and approval record are immutable and retrievable.

## 4. Loss diagnosis model

A post-mortem is evidence-first and multi-causal. It records candidate causes, confidence, supporting evidence, contradicting evidence, and missing evidence. Cause categories:
- strategy signal degradation;
- market-regime mismatch;
- entry/exit timing;
- position sizing and risk policy;
- execution quality (latency, spread, slippage, partial fills, rejects);
- market-data quality or timestamp alignment;
- fees, funding, and accounting;
- infrastructure or exchange incident;
- expected variance / inconclusive.

The system must not force a single cause. It must support `UNKNOWN` and `INSUFFICIENT_EVIDENCE`.

Required evidence for each completed trade or incident:
- strategy ID/version and parameter fingerprint;
- market-data source, symbol, interval, event-time and receive-time;
- signal and risk decision with reason;
- order lifecycle, exchange/client IDs, fills and fees;
- position snapshots before and after fills;
- realized/unrealized PnL, funding and account reconciliation;
- run mode, software commit, config fingerprint and clock source.

## 5. Core data model

All persisted records carry schema version, unique ID, event time, ingest time, correlation ID, and source.

- `TradeEpisode`: one strategy decision through order/fill/position outcome; links signals, orders, fills and market window.
- `LossIncident`: trigger, severity, affected strategy/symbol/account, halt ID, evidence references and incident status.
- `PostMortemReport`: metrics, candidate causes, evidence references, confidence, counter-evidence, unknowns and recommended next action.
- `ImprovementHypothesis`: falsifiable statement, expected mechanism, target metric, guardrail metrics, scope and rejection criteria.
- `ExperimentSpec`: baseline/candidate versions, code commit, parameter/config hash, dataset hash, time range, fees/slippage model, random seed and protocol.
- `ValidationReport`: in-sample, validation, out-of-sample and walk-forward results; costs; drawdown; turnover; exposure; sample size; uncertainty; benchmark comparison.
- `CandidateVersion`: immutable artifact reference, provenance, validation report, paper-trial evidence and promotion status.
- `RecoveryApproval`: approver identity, scope, timestamp, expiry, reason and exact candidate/config hash approved.

Use append-only persistence for events and decisions. Corrections are new compensating records, never silent edits. Store money/quantity using decimal-safe representation or integer scaled units; do not use binary floating point as the authoritative ledger representation.

## 6. Interfaces (conceptual C++17 contracts)

Keep contracts narrow and testable:
- `ITradingEventSink`: publish typed events from the trading engine.
- `IEvidenceStore`: append and query evidence by incident/trade/correlation ID.
- `IPostMortemAnalyzer`: produce a structured report from a closed evidence window.
- `ILossAttributor`: return multiple ranked causes with evidence and confidence.
- `IHypothesisGenerator`: produce falsifiable hypotheses, never direct runtime changes.
- `IExperimentRunner`: execute a frozen experiment specification.
- `IValidationEngine`: apply deterministic validation gates.
- `ICandidateRegistry`: store immutable candidate artifacts and provenance.
- `ICircuitBreaker`: latch/query halt state and reason; clear requires authorized recovery token.
- `IRecoveryPolicy`: evaluate recovery prerequisites independently of AI.

The current `Event` is too small for this responsibility: it has no stable event ID, correlation ID, strategy/version, order/fill IDs, structured payload, or schema version. Extend via typed domain events or versioned envelopes; avoid stuffing structured metadata into `action` strings.

## 7. Circuit-breaker policy

Trigger examples, all externally configured and validated:
- daily realized loss or equity drawdown exceeds a hard limit;
- rolling drawdown or loss streak exceeds policy;
- execution slippage/reject rate or market-data staleness breaches limits;
- account reconciliation fails;
- duplicate, out-of-order, overfilled, or unpriced fills are detected;
- risk manager or event/evidence pipeline enters an unsafe state.

On halt:
1. latch the halt with a unique incident ID and reason;
2. reject new risk-increasing orders at the final permission boundary;
3. preserve the ability to cancel orders and reduce exposure according to a separately tested emergency policy;
4. reconcile open orders, positions, fills, fees and funding;
5. persist the triggering evidence before any restart/recovery decision.

Do not automatically liquidate every open position on a halt. Exposure reduction is a separate policy based on position, market availability, and execution safety.

## 8. Experiment and promotion rules

- Freeze baseline and candidate code/config/data fingerprints before execution.
- Prevent look-ahead and survivorship leakage; split by time, not random rows.
- Include fees, funding, spread, slippage, rejected orders and realistic fill assumptions.
- Compare against the unchanged baseline and a simple benchmark.
- Report sample size and uncertainty; do not optimize only win rate or net profit.
- Evaluate maximum drawdown, tail loss, exposure, turnover, trade count, profit factor, risk-adjusted return and stability across regimes.
- Use walk-forward and untouched out-of-sample windows. Repeatedly inspecting the same holdout invalidates it.
- Candidate must pass paper trading with no critical data, execution, accounting, or risk incidents.
- Strategy promotion is atomic and versioned. Keep the previous known-good version and support immediate rollback.
- Live promotion requires explicit human approval bound to the exact candidate/config hash. No AI self-approval.

## 9. Recovery gates

Recovery is allowed only when all applicable checks pass:
1. halt cause is identified or explicitly classified as non-actionable expected variance;
2. account, orders and positions are reconciled;
3. no unresolved data-quality or execution-integrity incident remains;
4. risk controls and circuit-breaker tests pass;
5. candidate validation meets preconfigured acceptance thresholds;
6. paper-trial duration and minimum evidence volume are met;
7. rollback artifact and recovery plan are available;
8. required operator approval is valid and scoped to the exact version.

If any check fails or evidence is unavailable, remain HALTED or MANUAL_REVIEW.

## 10. Test strategy and acceptance criteria

Unit tests:
- every allowed and forbidden state transition;
- halt latching across restart;
- risk-increasing order denied while halted, risk-reducing path separately authorized;
- duplicate/out-of-order event handling and idempotent ingestion;
- missing evidence yields INSUFFICIENT_EVIDENCE, never a fabricated cause;
- experiment reproducibility from identical fingerprints and seed;
- time-split validation and look-ahead leakage tests;
- candidate rejection and rollback;
- AI service timeout/invalid output cannot clear a halt or alter live configuration.

Integration tests:
- simulated loss threshold -> halt -> evidence capture -> report -> experiment -> rejected candidate -> remain halted;
- successful candidate -> paper trial -> approval gate -> controlled recovery;
- crash/restart during every state transition;
- persistence failure and event replay;
- account mismatch blocks recovery.

Release acceptance:
- deterministic tests pass under normal and sanitizer builds;
- all state transitions and safety invariants have test coverage;
- no direct dependency from Evolution to exchange order APIs;
- audit trail can reconstruct a trade and its decision path;
- recovery is impossible without explicit policy approval;
- no claim of profitability is inferred from passing tests.

## 11. Delivery plan

1. **Foundation:** typed event envelope, durable append-only evidence store, correlation IDs, trade episode reconstruction.
2. **Safety:** independent circuit breaker, latched halt, risk-increasing order denial, restart persistence.
3. **Review:** deterministic metrics and post-mortem reports; initially rules/statistics, not generative AI.
4. **Experiments:** frozen experiment specs, time-series validation, walk-forward runner, baseline comparison.
5. **Candidate lifecycle:** immutable registry, paper trial, approvals and rollback.
6. **AI assistance:** hypothesis/report assistance behind a strict schema and sandbox; never grant execution or approval authority.

## 12. Current repository gaps

Based on the current architecture:
- `Event` and `EventBus` are in-memory and lack IDs/correlation/schema version; they are not an audit store.
- `EngineMetrics` covers only a few execution counters, not strategy/account performance.
- `IRiskManager` has a halt query but no separate incident/recovery protocol.
- `TradePermissionGate` currently represents run-mode permission, not a persistent incident circuit breaker.
- Current paper execution/replay is a suitable first test bed; production live trading is not implemented.
- Perpetual-futures accounting, fees/funding and full exchange reconciliation must be correct before recovery automation can be trusted.

Implementation must begin with the evidence and safety foundation, not an LLM or automatic parameter tuning.
