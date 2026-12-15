# Adaptive Market Regime and Strategy Routing

## Scope
BTCUSDT only. C++17. PAPER only. The first production-shaped regime model uses three market states: Uptrend, Downtrend and Range. Unknown is a fail-closed operational state, not a fourth market regime.

## Timeframes
- 4h: broad directional context and trend filter.
- 1h: primary regime classification; only closed candles update the state machine.
- 15m: entry timing, never allowed to override the 1h regime by itself.

## Regime-to-strategy mapping
- Uptrend -> trend-long strategy (pullback first, breakout as secondary setup).
- Downtrend -> trend-short strategy (rally rejection first, breakdown as secondary setup).
- Range -> range strategy; it may evaluate both long entries near support and short entries near resistance. It must not mechanically hold equal long and short notionals.
- Unknown / Transition -> no new entries.

The classifier uses EMA alignment and slope, price path efficiency / structure, and ATR-normalized movement. The first implementation is deterministic and interpretable. Its scores are research heuristics, not calibrated probabilities or validated thresholds. ADX/Bollinger features and walk-forward calibration remain follow-up work.

## Sentiment
A separate 0-100 fear/greed input is modeled independently from price regime. Bands use inclusive integer ranges: 0-19 extreme fear, 20-39 fear, 40-59 neutral, 60-79 greed, 80-100 extreme greed. The current model returns a risk multiplier; the PAPER sizing path still needs explicit integration before these multipliers can be treated as applied position sizing.

- Extreme fear (0-19): suggested risk multiplier 0.65. It is not a buy signal and must never trigger an automatic long or reverse a short.
- Fear (20-39): suggested risk multiplier 0.85.
- Neutral (40-59): suggested risk multiplier 1.00.
- Greed (60-79): suggested risk multiplier 0.90.
- Extreme greed (80-100): suggested risk multiplier 0.65.

When extreme fear occurs during a Downtrend, the system remains on the short regime and does not open a countertrend long merely because sentiment is low. A long strategy may become eligible only after the normal price-regime process confirms Uptrend on two consecutive closed 1h candles; the ordinary strategy handoff, order reconciliation and flat-position requirements still apply. Sentiment does not bypass these gates. This is a conservative confirmation rule, not a claim that a bottom has been identified.

Missing, future-dated or stale sentiment is unavailable; the router falls back to neutral risk scaling rather than fabricating a value. A fresh sentiment observation is required before sentiment-based risk reduction can be applied. A production adapter for the selected Binance sentiment source is not yet wired; no source is fabricated.

## State confirmation and handoff
- Two consecutive closed 1h candles confirm a regime transition by default.
- Hysteresis and cooldown prevent rapid flipping.
- All six pairwise transitions among Uptrend, Downtrend and Range are supported.
- On transition, old strategy loses permission to add exposure but may protect/manage existing exposure.
- Reconcile orders and protect existing position before handoff; this initial safe handoff waits for flat before activating the new strategy.
- Risk halt overrides every strategy.
- This is a conservative sequential handoff. Concurrent hedge-mode long/short position accounting is not implemented by this router and must not be represented as available.

## Account and execution constraints
- PAPER initial equity for a fresh account: 10,000 USDT.
- Risk per trade: 1% of current equity (initially 100 USDT).
- Maximum gross notional leverage: 1x.
- Target gross RR: 2.5.
- Fees and modeled slippage are applied by the existing paper execution/sizing components. Funding cost and full net-RR acceptance still require integration and validation.
- Existing saved PAPER checkpoints are not silently reset. If an old 100 USDT checkpoint exists, it will be restored as-is; archive/reset it deliberately before starting a new 10,000 USDT simulation.

## Validation status
The previous CI run passed on the then-current PR head, but every new commit must receive its own CI result before it is considered validated. No profitability claim is made.
