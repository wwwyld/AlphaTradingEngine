# Round 66 — Account-position gap versus OI, taker flow, and price context

Date: 2026-12-24  
Status: 72 checksum-verified daily samples analyzed; descriptive associations only

## Objective

Rounds 63–65 found that top-trader position ratio can disagree with account-count ratios. Round 66 asks whether this gap co-moves with open-interest changes, taker buy/sell imbalance, or short-horizon BTC price/volatility conditions.

Two separate gaps are used:

1. **Top position/account gap**
   `G_position = log(top-trader position ratio) - log(top-trader account ratio)`

   If the two candidate endpoints refer to the same top-trader cohort and ratio definitions, this is an algebraic proxy for the relative average position size of long accounts versus short accounts. This interpretation remains conditional on endpoint semantics.

2. **Top-account/global-account gap**
   `G_breadth = log(top-trader account ratio) - log(global account ratio)`

   This measures the difference between the top-trader account-count ratio and the all-account ratio.

## Reproducibility

- Script: [`account_position_gap_context66.py`](../../../tools/research/account_position_gap_context66.py)
- Workflow: [`ci.yml`](../../../.github/workflows/ci.yml), job `round66-account-position-context-audit`
- Successful run: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51515025889
- Artifact ID: `17738917250`
- Artifact: https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51515025889/artifacts/17738917250
- Sample: union of Round 64 fixed-15th and Round 65 seeded-random dates; 72 distinct dates, two samples per month from 2024-01 through 2026-12.
- All 72 Metrics and 72 5m Kline ZIPs passed publisher SHA256 verification.
- 20,704 valid joint ratio/auxiliary rows were analyzed.
- 32 rows were excluded because OI was zero or one/more candidate ratio values were missing. Affected dates: 2024-07-15 (26 zero-OI rows), 2025-01-28 (1 zero-OI row), and 2025-04-15 (5 zero-OI rows with null ratio fields).
- OI log changes were calculated only across contiguous 5-minute timestamps. There were 20,609 valid OI-change intervals and 23 noncontiguous/missing intervals; no multi-bar gap was treated as a 5-minute change.

## Finding 1 — no stable same-day linear relation to OI, taker flow, or volatility

The following are medians of daily Pearson correlations across 72 sampled days, using the zero-offset alignment:

| Relationship with top position/account gap | Median daily correlation | Range |
|---|---:|---:|
| OI 5m log change | 0.013 | -0.256 to 0.174 |
| Taker buy/sell log ratio | -0.026 | -0.244 to 0.176 |
| Absolute trailing-1h BTC return | 0.008 | -0.509 to 0.676 |
| Trailing-1h realized volatility | 0.012 | -0.785 to 0.802 |

For the top-account/global-account gap, the corresponding median daily correlations were:
- OI change: -0.013
- Taker buy/sell log ratio: 0.018
- Absolute 1h return: -0.031
- 1h realized volatility: 0.027

The medians are all close to zero, while the daily ranges are wide. The same-day relationship is therefore weak and inconsistent in this sample. It would be wrong to say the account-position gap is "caused by" OI, taker flow, or volatility based on these data.

## Finding 2 — the position/account gap has a strong calendar-year level shift

The median across daily mean gaps was:

| Year | Median daily top position/account gap | Positive-gap days |
|---|---:|---:|
| 2024 | -0.172 | 10 / 24 |
| 2025 | +0.397 | 20 / 24 |
| 2026 | -0.167 | 9 / 24 |

A positive value means the candidate top-trader position ratio is larger than the candidate top-trader account ratio on a log scale. Conditional on both endpoints representing the same top-20%-by-margin-balance cohort, this is consistent with long-side positions being larger per long account relative to short-side positions per short account. It is not a direct observation of individual account sizes.

The sign shift is not isolated to one coarse price state. Median daily gap by trailing-1h price state was:

| Year | Up | Down | Range |
|---|---:|---:|---:|
| 2024 | -0.038 | -0.168 | -0.182 |
| 2025 | +0.398 | +0.439 | +0.397 |
| 2026 | -0.169 | -0.150 | -0.168 |

Within each year, the three price-state medians are relatively close compared with the year-to-year level shift. This suggests the sampled gap is more calendar-year-dependent than simply an up/down/range discriminator. It does not establish why the level shifted.

## Finding 3 — timestamp offset sensitivity does not change the near-zero median result

The daily correlation medians at Metrics-to-Kline offsets of -5m, 0m, and +5m remained close:
- Position/account gap vs OI change: approximately 0.010–0.013.
- Position/account gap vs taker ratio: approximately -0.031 to -0.023.
- Position/account gap vs absolute 1h return: approximately 0.004–0.018.
- Position/account gap vs 1h realized volatility: approximately -0.015 to 0.014.

This is a robustness check over nearby joins, not certification of Metrics observation time or earliest public availability.

## Interpretation

The current evidence supports a narrower structural description:

1. Account-count ratios move together much more consistently than top-trader position ratio.
2. The top position/account gap varies substantially by calendar year in the sampled dates.
3. That gap has little stable same-day linear association with OI changes, taker imbalance, or 1h volatility/absolute return.
4. Coarse price state does not explain the large year-level gap shift in this sample.

A plausible research hypothesis is that the distribution of position size across long and short accounts changes over time, independently of the count of accounts on each side. This remains a hypothesis, not a causal explanation.

## Limitations

- Candidate Metrics field-to-REST mappings are not certified by historical row-level reconciliation.
- Top-trader account and position endpoints require API-key access; no credentials were requested or used.
- Metrics `create_time`, field-specific observation windows, archive object versions, and earliest availability remain incompletely certified.
- OI and taker ratio fields have their own temporal semantics. Nearby offset stability does not solve availability-time leakage.
- One fixed date and one seeded-random date per month are still only 72 selected days, not a full daily panel.
- Pearson correlations summarize contemporaneous linear association and may miss nonlinear or lagged relationships.
- No psychological state is directly measured; no causal mechanism or trading signal is established.

## Decision

Do not add these fields to a strict point-in-time model yet.

The next useful step is not another same-day correlation. It is a field-level temporal-contract audit for the three ratio fields and the auxiliary OI/taker fields, followed by a wider daily panel with archived object versions and conservative availability delays. Only then should lead/lag or predictive tests be attempted.
