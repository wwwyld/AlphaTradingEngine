# T1 — G26/G28 transaction-cost stress replay

## Scenario definitions

- Base: recorded fees, recorded slippage and recorded historical funding.
- Stress: slippage multiplied by 3; fee rate and historical funding unchanged.
- Extreme: slippage multiplied by 5; positive funding income removed and negative funding payments doubled; fees unchanged.

Every trade is checked against gross PnL minus fees plus funding = recorded net PnL. Slippage is already embedded in execution prices and is reported separately for attribution.

## Results

| Group | Scenario | End equity (USDT) | Return | PF | Win rate | Trades | Fees | Slippage | Funding | Closed-trade DD proxy |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| G26 | Base | 8,608.3452 | -13.9165% | 0.9495 | 30.2712% | 1143 | 3,961.5699 | 1,584.6281 | -44.8840 | 33.7198% |
| G26 | Slippage x3 | 5,439.0889 | -45.6091% | 0.8460 | 28.3465% | 1143 | 3,961.5699 | 4,753.8844 | -44.8840 | 57.6050% |
| G26 | Slippage x5 + adverse funding x2 | 1,883.6728 | -81.1633% | 0.7455 | 26.4217% | 1143 | 3,961.5699 | 7,923.1407 | -431.0439 | 87.1421% |
| G28 | Base | 8,663.8376 | -13.3616% | 0.9514 | 30.2712% | 1143 | 3,960.3290 | 1,584.1318 | -49.9223 | 33.6747% |
| G28 | Slippage x3 | 5,495.5740 | -45.0443% | 0.8476 | 28.3465% | 1143 | 3,960.3290 | 4,752.3953 | -49.9223 | 57.4394% |
| G28 | Slippage x5 + adverse funding x2 | 1,945.4032 | -80.5460% | 0.7470 | 26.4217% | 1143 | 3,960.3290 | 7,920.6589 | -431.8295 | 86.7176% |

## Interpretation

- Both groups are cost-sensitive: Stress PF is below the 0.95 threshold (G26 0.8460; G28 0.8476).
- G28 remains slightly ahead of G26, but does not change the conclusion: neither baseline nor stress PF reaches 1.0.
- Stress/Extreme are ledger repricing sensitivities, not full counterfactual engine backtests. Original quantities, entry/exit times and fills are preserved; changed costs do not feed back into sizing, margin, liquidation, order acceptance or later strategy decisions.
- Closed-trade DD proxy is calculated only at trade exits. It omits intratrade mark-to-market excursions and is not the engine-reported maximum drawdown.
- Base/Stress use historical funding. Extreme is a conservative deterministic penalty, not a forecast.

## Reproduction

    python3 scripts/analyze_cost_stress.py --input-dir reports --output reports/cost_stress_G26_G28.md
