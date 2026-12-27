# Round 66 — Account-position gap versus OI, taker flow and price context

Date: 2026-12-24  
Status: checksum-verified 72-date exploratory panel executed

## Objective

Rounds 63–65 found that account-count ratios and top-trader position ratio can disagree in absolute direction and short-term changes. Round 66 tests whether the relative gap is associated with:
- open-interest changes;
- taker buy/sell ratio;
- trailing 1-hour BTC return and realized volatility;
- coarse up/down/range price states.

This is a context/association test, not a predictive model.

## Reproducibility

- Script: [`account_position_gap_context66.py`](../../../tools/research/account_position_gap_context66.py)
- Workflow: [`ci.yml`](../../../.github/workflows/ci.yml), job `round66-account-position-context-audit`
- Run: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51514490445
- Artifact ID: `17739630739`
- Artifact: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51514490445/artifacts/17739630739
- Sample: union of Round 64 fixed 15th-of-month dates and Round 65 seeded within-month dates, January 2024–December 2026.
- 72 unique dates; 144 archive ZIP objects (72 Metrics + 72 BTCUSDT 5m Kline); all 144 publisher SHA256 checks passed.
- 20,704 valid rows across the panel. 69 dates had 288 valid ratio/auxiliary rows; three dates had fewer: 2024-07-15 (262), 2025-01-28 (287), 2025-04-15 (283). Invalid/missing values were excluded, not imputed.
- Each day is treated as one replication unit for cross-day summaries. Intraday 5m rows are serially dependent.

## Gap definition

Let:
- (R_g): candidate global account long/short ratio;
- (R_a): candidate top-trader account long/short ratio;
- (R_p): candidate top-trader position long/short ratio.

Define:
[
G=log(R_p)-rac{1}{2}[log(R_g)+log(R_a)]
]

Positive (G) means the top-trader position ratio is higher relative to the geometric mean of the two account-count ratios. Negative (G) means it is lower. This is a relative ratio gap, **not** an absolute position-size estimate, and it does not mean that positions are larger or that a particular group is trading.

## Finding 1 — no stable daily linear relationship with OI change or taker ratio

For each day, the script calculates the Pearson correlation between (G) and:
- the adjacent 5-minute log change in reported open interest;
- the log taker buy/sell volume ratio;
- absolute trailing 1-hour return;
- trailing 1-hour realized volatility.

Median of daily correlations across 72 dates, at zero timestamp offset:

| Pair | Median daily correlation | Range across dates |
|---|---:|---:|
| Gap vs 5m OI log change | 0.013 | -0.296 to 0.188 |
| Gap vs log taker buy/sell ratio | -0.021 | -0.248 to 0.149 |
| Gap vs absolute 1h return | 0.014 | -0.506 to 0.642 |
| Gap vs 1h realized volatility | 0.007 | -0.782 to 0.773 |

The medians are all close to zero, and daily ranges span both positive and negative values. The data do not support a stable same-day linear association between this relative ratio gap and these contextual variables.

This is a meaningful negative result: do not explain the ratio divergence as a reliable proxy for OI expansion, aggressive buying/selling, or volatility.

## Finding 2 — the conclusion is insensitive to a ±5-minute join shift

Median daily correlations at -5m / 0m / +5m:

| Pair | -5m | 0m | +5m |
|---|---:|---:|---:|
| Gap vs OI log change | 0.012 | 0.013 | 0.018 |
| Gap vs taker log ratio | -0.021 | -0.021 | -0.021 |
| Gap vs absolute 1h return | 0.006 | 0.014 | 0.016 |
| Gap vs 1h realized volatility | 0.005 | 0.007 | 0.017 |

The near-zero daily median associations persist under these three alignment choices. This is only a sensitivity check. It does not certify the archive's observation-time or earliest-availability contract.

## Finding 3 — coarse price-state differences are small and not decisive

Across daily state summaries at zero offset, the median of daily mean gap values was:
- up state: 0.091 (64 dates with up observations);
- down state: 0.081 (64 dates);
- range state: 0.108 (72 dates).

These small differences are not a stable regime separator. The state thresholds (trailing 1h return above +0.5%, below -0.5%, or between) are exploratory and were not optimized. The result does not show that the ratio gap predicts a transition from range to trend or vice versa.

## Interpretation

The evidence currently supports a narrower picture:

1. Account-count and position-weighted ratios are distinct dimensions (Rounds 63–65).
2. Their relative gap varies substantially from day to day.
3. The gap does not have a stable same-day linear relationship with OI changes, taker ratio, or short-horizon volatility in this 72-date sample.
4. A useful next hypothesis is that the gap may describe positioning composition or cohort dispersion, rather than immediate directional pressure. That hypothesis needs direct validation and must not be treated as fact.

## Limitations

- The three Metrics field mappings remain candidate mappings; historical row-level REST reconciliation is incomplete.
- Top-trader account and position endpoints require API-key access. No credentials were requested or used.
- Archive checksum verification proves byte integrity against publisher checksums, not semantic correctness or earliest public availability.
- The Metrics observation-time and version contracts are not fully certified.
- OI and taker ratio are themselves aggregate measures; their own timestamp and interpretation limitations remain.
- Pearson correlation tests linear same-day co-movement and can miss nonlinear, lagged, threshold, or event-conditioned relationships.
- The 72 dates are a structured sample, not every day in the three-year period.
- No causal mechanism, psychological state, predictive edge, or trading signal is established.

## Decision

Do not use the account-position gap as a proxy for OI expansion, taker pressure, or volatility. The same-day linear associations are near zero and unstable.

Before moving toward prediction, the next research step should test **event sequencing**: whether unusually large gap changes tend to occur before, during, or after independently defined market-state transitions. That requires strict timestamp availability, event-level sampling, controls for volatility and trend persistence, and out-of-time validation. Unverified fields remain excluded from strict point-in-time models.
