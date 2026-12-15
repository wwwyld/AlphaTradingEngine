# Market Regime Detection and Strategy Handoff (v1)

## Scope

This increment adds a deterministic, testable state machine and a safe strategy-permission handoff controller. It does not infer regime scores from candles, generate trading signals, submit orders, or enable live trading.

The intended market is BTCUSDT. The planned timeframe contract is 4h for broad direction, 1h for regime classification, and 15m for entry timing. The state machine is updated only with closed 1h candles.

## Regime states

- `Accumulation`: range / mean-reversion strategy.
- `MarkupInitiation`: breakout strategy.
- `Markup`: trend-long strategy.
- `Distribution`: defensive / reduce-risk strategy.
- `Markdown`: trend-short strategy.
- `Capitulation`: reversal strategy, only after separate confirmation.
- `Unknown`: no new strategy entries.

The market may skip stages, revisit a prior stage, or transition to Unknown. The implementation does not force a fixed cycle.

## Score contract

An upstream detector supplies six finite confidence scores in [0, 1], one per known regime. Scores are confidence estimates, not probabilities unless calibrated as such. Score generation and calibration are deliberately separate from transition logic.

Initial defaults (research parameters, not validated trading parameters):

- enter confidence: 0.70
- exit confidence: 0.45
- minimum challenger advantage: 0.10
- confirmation: 2 consecutive closed 1h candles
- cooldown: 2 subsequent closed 1h candles after a transition

A challenger must meet the entry threshold and exceed the current regime score by the minimum advantage. If the current regime falls below the exit threshold and no replacement qualifies, the state transitions to Unknown after confirmation. Forming, invalid, duplicate, or out-of-order candles are ignored.

## Handoff contract

1. The incoming regime requests a strategy change.
2. The current strategy immediately loses permission to increase exposure.
3. The current strategy may continue managing/protecting its existing position.
4. Risk halt blocks all new entries and blocks handoff activation.
5. Existing protective state must be confirmed.
6. Open orders must be reconciled.
7. The symbol must be flat before the incoming strategy receives entry permission.
8. The incoming strategy then becomes the sole strategy with new-entry permission.

This intentionally prefers a brief no-entry interval over overlapping or conflicting exposure. The controller does not close positions itself.

## Existing engine integration

- Reuse `account::PositionManager` for actual position state.
- Reuse `RiskManager` / position sizing for risk approval.
- Reuse existing order and execution state machines for order reconciliation and execution.
- Do not add another position manager, risk engine, or order executor.
- Keep this increment disconnected from live order submission until score generation, paper integration, replay tests, and safety review are complete.

## Acceptance tests

- initial regime confirmation requires consecutive closed candles;
- hysteresis prevents weak challengers from flipping the regime;
- cooldown prevents immediate reversals;
- invalid, forming, duplicate, and out-of-order inputs are rejected;
- low-confidence markets can transition to Unknown;
- old strategy entry permission is revoked during handoff;
- old strategy may manage its protected position;
- new strategy waits for order reconciliation and a flat position;
- risk halt blocks activation.

## Not yet implemented

- raw OHLCV-to-score feature extraction;
- 4h/1h/15m multi-timeframe agreement;
- strategy signal generation for all six regimes;
- event persistence and restart recovery for regime state;
- backtest / walk-forward evaluation of score thresholds;
- wiring into the PAPER runtime.
