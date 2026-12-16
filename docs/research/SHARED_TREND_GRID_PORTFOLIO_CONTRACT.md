# Shared Trend + Dynamic Grid Portfolio Contract

Status: implementation contract for Issue #22. This document does not claim that the combined portfolio has been implemented or backtested.

## Objective

Run the existing BTCUSDT trend sleeve and the dynamic support/resistance range-grid sleeve through one deterministic 1-minute execution engine. The engine must own exactly one equity balance, one open-position inventory, one aggregate stop-risk budget, one gross-notional/leverage limit, one fee/funding ledger and one drawdown series.

The current standalone `RegimePortfolioBacktest` and `DynamicRangeGridSimulator` are useful isolated baselines, but their results must not be added together or presented as a combined portfolio result.

## Decision and execution clocks

- Market data is preloaded local BTCUSDT USD-M 1m OHLCV. No network access or download is allowed during replay.
- Strategy features and regime decisions are computed only from fully closed 15m/1h/4h candles.
- A 15m trend signal becomes actionable at the first 1m bar whose open time is strictly later than the signal candle close time.
- A range-grid plan is revised only when a new fully closed H1 candle is available, and is actionable at the first 1m open strictly after that H1 close.
- The regime state used at a 1m open is the latest fully closed 15m decision. Unknown is fail-closed.
- Never use the current 1m candle high, low or close to make a decision executed at that same candle open.

## Routing

| Confirmed regime | New entries |
|---|---|
| Uptrend | Uptrend trend strategy only |
| Downtrend | Downtrend trend strategy only |
| Range | Dynamic support/resistance grid only |
| Unknown / invalid inputs | No new entries; cancel resting grid orders and execute the configured risk-off handoff |

A Range regime with an ineligible range height, insufficient net RR, or too few eligible levels stays flat. It must not silently fall back to Bollinger-band mean reversion. The existing range mean-reversion strategy remains available only as a separately named research baseline.

## One shared account

Initial research equity is 10,000 USDT. Defaults for the comparison are max aggregate stop-risk 1.0% of current marked equity and max gross notional 1.0x current equity.

For every candidate entry, calculate risk at its adverse stop fill including entry fee, exit fee and adverse stop slippage. Let:

- `openRisk` = sum of modeled stop-loss cash risk for every open trend and grid position;
- `candidateRisk` = modeled stop-loss cash risk of the candidate;
- `riskCap` = current marked equity multiplied by 0.01;
- `openNotional` = sum of absolute entry notional of every open position;
- `candidateNotional` = candidate quantity multiplied by adverse entry fill;
- `notionalCap` = current marked equity multiplied by 1.0.

An entry is permitted only when both `openRisk + candidateRisk <= riskCap` and `openNotional + candidateNotional <= notionalCap`, and all per-side / order-count constraints pass. No sleeve receives a separate risk allowance. If several entries become actionable on the same minute, use a documented deterministic priority (trend signal first, then grid orders sorted by distance-to-market and stable order ID) and re-evaluate remaining capacity after each fill. The priority must remain identical in all paired experiments.

Grid plan quantity is a requested maximum, not a bypass around the account budget. Size it down to remaining shared risk and notional capacity or skip it. A resized order must still pass its net RR test.

## Grid eligibility and costs

- Bounds are calculated from the configured trailing, closed-H1 window only.
- Range height is the absolute support/resistance difference and must pass the configured ATR-height floor.
- Each proposed level is assessed independently; a wide overall range cannot rescue an individually poor level.
- Every enabled level must have net reward/risk >= 2.5 after entry/exit fees, adverse entry/exit slippage, estimated holding-period funding and the configured safety margin.
- If fewer than the configured minimum number of levels pass, the whole grid plan is ineligible.
- No trades are opened merely to increase trade count.

## Handoff and inventory lifecycle

At the first actionable 1m open after a regime change:
1. Stop creating entries for the previous sleeve.
2. Cancel all pending grid orders from the previous range episode.
3. Apply the declared handoff policy to open inventory. The baseline experiment uses immediate market unwind at that 1m open with adverse slippage and taker fees. A delayed-unwind variant, if studied, must be a separate labelled ablation.
4. Preserve the original entry, stop, target, funding accrued and fee history until the position is closed. Never rewrite a filled position's geometry when H1 bounds change.
5. Start the new sleeve only after the previous episode's handoff actions have been processed. A new Range episode gets new order IDs and a fresh plan; it does not inherit old pending orders.

H1 plan revisions inside an uninterrupted Range episode may cancel/replace resting orders but must not reset positions, equity, accrued funding, realized PnL or drawdown.

## Unified event ledger

One append-only, timestamp-ordered portfolio ledger must contain, at minimum:

- signal/decision: source sleeve, regime, decision candle close, actionable timestamp, strategy/setup, reason and relevant feature snapshot;
- order lifecycle: placed, resized, blocked, filled, cancelled, rejected;
- position lifecycle: entry, stop, target, regime unwind, end-of-data unwind;
- cost events: entry/exit fee, entry/exit slippage, every funding settlement; closed trades report entry slippage, exit slippage and their total separately in quote currency;
- account snapshots: cash/equity, realized PnL, unrealized PnL, open risk, gross notional, margin headroom and drawdown.

Every close must reconcile: `netPnl = grossPnl - entryFee - exitFee + signedFunding - any separately itemized costs`. Funding cash is booked once at settlement and must not be added again to equity at close.

## Sentiment input

The G2 input is an internally calculated sentiment proxy, not a claim to reproduce Binance's published Fear & Greed index. Daily factors are momentum (30d/90d), drawdown from the trailing 30d high, downside volatility, taker-buy base-volume ratio and mean funding rate. Each factor is converted to a historical percentile using only prior daily observations; drawdown and downside-volatility percentiles are inverted so higher stress lowers the sentiment score. The composite weights are 25% momentum, 25% drawdown, 20% downside volatility, 15% taker-buy pressure and 15% funding. A daily observation is usable only after its UTC day has closed and the minimum 90-observation history is available.

## Paired experiments and out-of-sample tournament

- G0: no multidimensional strategy matrix.
- G1: multidimensional strategy matrix.
- G2: multidimensional strategy matrix plus the internally calculated sentiment index.
- All three groups use identical BTCUSDT 1m execution bars, M15/H1/H4 decisions, 10,000 USDT initial equity, 1% shared stop-risk cap, 1.0x gross leverage cap, fee/slippage assumptions, funding events and fill rules.
- Use six months of causal warm-up followed by up to 30 consecutive 30-day OOS segments. Each group runs continuously across the complete OOS interval; do not liquidate positions at segment boundaries. The segment ledger attributes closed trades to the segment in which they exit.
- This harness does not retrain or select strategy parameters independently in each segment. It is a fixed-rule paired OOS comparison, not a parameter-optimizing walk-forward.
- Trend target RR defaults to 2.5. Each grid level must independently pass net RR >= 2.5 after fees, adverse slippage, safety margin and estimated funding drag.
- Grid funding drag is estimated from the absolute mean funding rate in the 30 days immediately before the OOS start, scaled to the configured planned holding period (default 24 hours). The estimate is frozen for this paired run; actual historical funding is settled at every OOS funding event.
- Report each group: final equity, net return, max drawdown, profit factor, win rate, trade count, trend/grid trade split, consecutive losses, fees, funding, regime transitions, eligible grid revisions and per-segment closed-trade PnL.
- The current harness does not yet run fee/slippage stress variants or compute full per-segment mark-to-market drawdown. Those remain follow-up validation tasks, not completed results.

## Required deterministic tests

1. A trend position consumes the shared 1% risk budget; a grid fill that would exceed it is blocked or resized.
2. A grid position consumes the same risk budget; a trend entry that would exceed it is blocked or resized.
3. Combined trend + grid gross notional never exceeds 1.0x equity.
4. Same-minute candidate priority is deterministic and stable across repeated runs.
5. Range -> Uptrend / Downtrend / Unknown cancels resting grid orders and unwinds grid inventory at the first actionable 1m open.
6. A later Range episode cannot revive old order IDs or old inventory.
7. H1 bounds revision preserves open-position entry/stop/target and all accrued costs while reconciling only pending orders.
8. Funding at an exact 1m open is settled before decisions/fills at that open; funding after a position's exit is not charged.
9. Same-minute stop and target ambiguity resolves conservatively (stop first); gap-through stops fill at the adverse open.
10. Closed-candle timestamp assertions reject any look-ahead schedule.
11. OOS fold reset returns equity and inventory to the declared starting state with no cross-fold carry.
12. Every ledger trade reconciles to the account equity delta and aggregate fees/funding.

## Offline data preparation and completion gates

- The committed 1m ZIP archives are the source of truth. Run `bash scripts/materialize_btcusdt_1m_cache.sh` to verify each SHA-256 checksum, materialize the local 1m cache and derive daily sentiment factors from OHLCV, taker-buy volume and funding history. This step performs no network download.
- The materializer also checks the manifest row count and strict 60,000 ms continuity before it writes the final cache files.
- Run `binance_trader --shared-portfolio-tournament --start-ms=1701388800000 --cache-dir=data/historical/binance_um/BTCUSDT` to execute the paired G0/G1/G2 tournament from local files only.
- For the committed archive window, `1701388800000` is 2023-12-01 00:00 UTC; the harness reserves the first six months for causal warm-up and evaluates the next 30 fixed 30-day OOS segments.
- The runner writes one trade ledger and one segment summary CSV for each group.
- Gate A: current C++ build and deterministic tests compile and pass.
- Gate B: offline materialization passes row-count, 1m continuity and archive checksum validation.
- Gate C: the combined G0/G1/G2 OOS tournament completes and produces all six CSV reports.
- Gate D: reconcile trade-ledger PnL, fees and funding to account equity; inspect regime handoffs and the largest drawdown before interpreting results.

CI success alone is not evidence of strategy profitability. Do not merge this PR or describe any group as superior until the historical run and ledger audit are complete.
