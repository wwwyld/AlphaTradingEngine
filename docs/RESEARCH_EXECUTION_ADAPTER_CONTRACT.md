# Research Execution Adapter Contract

Status: contract implemented in part. The isolated adapter is implemented in `include/research/ResearchExecutionAdapter.h`; report projection and legacy backtest migration remain pending.
Scope: offline research/backtest only. This adapter must never submit exchange orders or share state with PAPER/LIVE accounts.

## 1. Problem this solves

The regime backtest currently maintains its own `equity`, position, fees, and funding calculations, while `ResearchAccountLedger` independently maintains wallet balance, signed position, realized/unrealized PnL, fees, funding, margin, and risk mode. Maintaining both as independent accounting authorities creates drift risk: a report can look profitable while the account ledger says something different.

The target is one accounting authority: every accepted simulated fill and funding event is applied to `ResearchAccountLedger`; reports are derived from ledger snapshots and immutable trade/event records.

## 2. Non-goals and safety boundary

- No exchange REST/WebSocket order submission.
- No use of the existing PAPER account, `core::Execution`, or LIVE account state.
- No real order IDs or credentials.
- No strategy implementation in Python; production implementation remains C++17.
- No strategy tuning or profitability claims in this phase.
- No change to the existing backtest result contract until parity tests pass.

## 3. Data flow

```text
Closed-bar market data
  -> regime + strategy signal
  -> ResearchExecutionAdapter
       1. validate signal and timestamp
       2. derive signed order quantity / expected execution price
       3. ResearchAccountLedger::checkOrderRisk(...)
       4. deterministic simulated fill (fee + slippage)
       5. ResearchAccountLedger::applyFill(...)
       6. emit immutable ResearchExecutionEvent
  -> mark-to-market / funding events in timestamp order
  -> snapshot + event journal
  -> report projection (equity curve, trades, fees, funding, drawdown)
```

The adapter orchestrates; it does not own a second wallet, position, average entry, PnL, or margin calculation.

## 4. Proposed C++ contracts

Implemented API types are listed below. `ResearchReportProjector` remains a future component.

- `ResearchExecutionRequest`: requestId, symbol, signedQuantity, expectedPrice, stopPrice, timestampMs, reduceOnly, feeRate, slippageBps.
- `ResearchExecutionEvent`: eventId, requestId, outcome, optional `ResearchFill`, risk result, rejection reason.
- `ResearchExecutionAdapter`: owns/references exactly one `ResearchAccountLedger` and immutable execution-cost configuration; exposes `execute(request)`, `markToMarket(price, timestampMs)`, `applyFunding(event)`, and read-only `snapshot()`.
- `ResearchReportProjector`: consumes ordered execution/funding/mark events plus ledger snapshots; it may aggregate metrics but may not mutate or reconstruct account balances.

The implemented adapter receives `ResearchAccountLedger&` and does not own a second account state. It validates that its symbol, taker fee, and slippage assumptions exactly match the ledger configuration. It does not yet persist an event journal or implement `ResearchReportProjector`.

## 5. Event and accounting rules

1. All timestamps use Unix milliseconds, matching candle `openTimeMs/closeTimeMs` and `FundingEvent::timestampMs`. Reject backwards event time.
2. For a closed-bar signal, earliest simulated entry is the next bar open. Same-bar look-ahead execution is forbidden.
3. Execution price includes adverse slippage exactly once. Do not apply slippage again inside the ledger.
4. Fee amount is computed from actual simulated fill quantity and fill price exactly once. The ledger receives the final fee amount.
5. Funding uses the ledger's current signed position and mark price. Positive funding rate means longs pay and shorts receive. A funding event must be applied at most once.
6. Mark price is separate from execution price. A fill must not overwrite a valid current mark.
7. Every fill and funding event has a unique stable ID. Duplicate events are observable as duplicates and must not mutate the account.
8. Event ordering at an identical timestamp must be deterministic and documented. The adapter must not silently reorder fills and funding.
9. Actual simulated fills are recorded even if they cause a risk breach; pre-trade risk checks only gate new requests.
10. ReduceOnly/Liquidating requests may only strictly reduce absolute exposure and may not reverse the position.
11. Reports use ledger snapshots as the source of wallet, position, equity, fees, funding, and margin. Do not sum trade PnL into a second equity curve.

## 6. Compatibility and migration

The existing `RegimePortfolioBacktest::run` currently owns an independent accounting loop. Do not replace it in one large rewrite.

Migration sequence:
- A. Implement the adapter as an isolated research module and unit-test risk rejection, fills, fees, slippage, duplicate IDs, timestamp ordering, funding, partial close, reversal, and reduce-only behavior.
- B. Build a small deterministic scenario runner that feeds the same explicit event sequence to the legacy calculation and the adapter/ledger.
- C. Require exact agreement within documented floating-point tolerance for final equity, position, realized PnL, fees, and funding. Also compare per-event snapshots, not just final totals.
- D. Add long, short, partial close, multiple funding events, stop exit, target exit, gap-through-stop, and end-of-data liquidation parity cases.
- E. Only after A-D pass, refactor the regime backtest to use the adapter. Preserve public result fields and prove old/new parity on a fixed fixture.
- F. Remove duplicate accounting state only after the parity suite passes in CI.

## 7. Required acceptance tests

- Risk-approved request produces exactly one fill and one ledger mutation.
- Risk-rejected request produces no fill and no account mutation.
- Duplicate request/fill/funding ID cannot double-apply.
- Long and short PnL signs are correct.
- Partial close preserves average entry; reversal resets average entry to reversal fill price.
- Positive funding debits long and credits short; repeated settlements use the position and mark price at each settlement.
- Entry/exit fees and adverse slippage are charged once, on actual fills.
- A fill timestamp earlier than the latest ledger event is rejected.
- ReduceOnly/Liquidating cannot add exposure or reverse.
- Report wallet/equity/position/fees/funding exactly match ledger snapshots at every checkpoint.
- CI must test the new adapter target and all existing tests.

## 8. Known semantic decisions to settle before implementation

- The backtest currently books funding into its local equity at funding-event processing time; ledger funding uses the ledger mark price at the time `applyFunding` is called. The adapter must set/update mark price according to the explicit event-time contract before applying funding.
- The current backtest settles funding through candle open before intrabar barrier checks, and through candle close only when the position survives the candle. A future event-driven engine must preserve this ordering or explicitly version the changed semantics.
- Current OHLC stop/target ambiguity is conservative: if both barriers are touched in one candle, stop is assumed first. Keep this unchanged during accounting migration.
- The ledger currently accepts funding timestamps that are equal to the last event timestamp but rejects older timestamps; funding timestamp uniqueness is separately enforced. Define same-timestamp tie ordering in the adapter tests.
- `ResearchAccountLedger::markToMarket` accepts a price but no timestamp. The adapter must enforce timestamp monotonicity around mark events until a timestamped ledger API is deliberately introduced.
- Ledger funding event rate and mark price are separated: `LedgerFundingEvent` contains rate and timestamp only, while mark price comes from the current ledger snapshot.

## 10. Current implementation status

Implemented in the current PR branch:
- `ResearchExecutionAdapter` with a reference to the sole `ResearchAccountLedger`.
- Signed quantity convention: positive buys, negative sells.
- Risk admission before simulated execution; rejected requests do not mutate the ledger.
- Deterministic adverse taker slippage and taker fee calculation; actual fill price and fee are applied once through `applyFill`.
- Adapter refuses to initialize if symbol, fee rate, or slippage assumptions differ from the ledger risk configuration.
- Request-ID replay protection.
- A mark-price update at the exact request timestamp is required before simulated execution.
- Funding requires a mark-price update at the exact funding timestamp; stale/missing mark data is rejected.
- Monotonic event-time checks at the adapter boundary.
- Tests for long and short simulated fills, fees, adverse slippage, funding sign, duplicate request IDs, stale marks, risk rejection, reduce-only partial close, reversal rejection, and the 1x fee-reserved exposure boundary.

Not implemented yet:
- Persistent research event journal and replay from disk.
- Partial fills and multi-fill order lifecycle.
- `ResearchReportProjector` and ledger-snapshot-based report generation.
- Adapter integration into `RegimePortfolioBacktest`.
- Adapter/backtest parity fixtures for stop exits, target exits, gap-through-stop, and end-of-data liquidation.
- Exact-HEAD CI verification of the short parity fixture added in `bdca83f`.
- Per-event snapshot comparison across every intermediate checkpoint; the current long fixture compares selected checkpoints and final totals.

The adapter implementation passed 8/8 CTest cases on commit `c05bd72`. Commit `2b62ad2` adds and passes a deterministic long-trade reconciliation fixture that drives entry, funding, and exit through `ResearchExecutionAdapter` into `ResearchAccountLedger`, then compares final wallet/equity, realized PnL, fees, funding, and flat position against the legacy backtest result. The fixture also checks entry/exit fill prices and fees plus the post-entry wallet and funding checkpoint. Commit `bdca83f` adds the corresponding deterministic short-trade backtest -> adapter -> ledger fixture, including a positive funding payment to the short, entry/exit fill and fee checks, post-entry wallet check, and final accounting parity assertions. The short fixture is committed but its exact-HEAD CI verification is pending. The same test executable retains a separate direct-ledger short scenario covering two funding settlements and a partial close. CI run `52190078684` passed for long-fixture HEAD `2b62ad2079d1fe5cb25f93d7a14a0a908008f143`; it does not verify `bdca83f`.

## 9. Exit criteria

This design is not complete merely because the adapter compiles. Completion requires deterministic per-event parity, all acceptance tests green on the exact PR HEAD, and confirmation that no path reaches exchange order submission or existing PAPER/LIVE account state.
