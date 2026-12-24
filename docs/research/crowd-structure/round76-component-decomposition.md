# Round 76 — cohort-component decomposition of pre-transition instability

Date: 2026-12-24
Script: `tools/research/ratio_gap_component_decomposition76.py`
Workflow: [51618172015](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51618172015) — completed successfully; Round73, Round74, Round75, and Round76 all passed.
Artifact: `g29-round73-pretransition-placebo-51618172015` (ID 17781670804), containing publisher-checksummed source archives and all four round JSON outputs.

## Question

Which component of the three Binance Metrics cohort ratios contributes most to the non-directional pre-transition path signal?

The objective is not to predict long/short. It is to identify whether changes in account-vs-position composition may provide a market-instability context signal.

## Design

- Reuses the same 82 Round73 matched event/control pairs.
- Training: 2024 only, 26 pairs across 15 dates.
- Test: 2025–2026, 56 pairs across 32 dates.
- For each feature, fit one threshold on 2024 by maximizing Youden J, then freeze it for the 2025–2026 test.
- Measure the sum of absolute step-to-step changes over the 30m-to-5m pre-onset window.
- Date-cluster bootstrap: 2,000 resamples, preserving same-date matched pairs.
- Seven candidate feature families are explored; no multiple-comparison correction is applied.

## Preliminary local recomputation

| Feature path | Frozen 2024 threshold | OOS AUC | AUC date-bootstrap 95% CI | OOS balanced accuracy | BAcc 95% CI |
|---|---:|---:|---:|---:|---:|
| Global account log ratio | 0.014369 | 0.621 | [0.507, 0.725] | 59.8% | [50.0%, 68.3%] |
| Top trader account log ratio | 0.008163 | 0.637 | [0.528, 0.741] | 59.8% | [50.9%, 68.5%] |
| Top trader position log ratio | 0.006239 | 0.673 | [0.582, 0.757] | 62.5% | [55.1%, 69.5%] |
| Account cohort gap (top account − global account) | 0.004349 | 0.670 | [0.564, 0.765] | 60.7% | [51.9%, 68.4%] |
| Position/account gap (top position − top account) | 0.010155 | **0.690** | [0.583, 0.790] | **65.2%** | [56.5%, 73.8%] |
| Composite G | 0.012417 | 0.670 | [0.569, 0.779] | 64.3% | [56.0%, 72.8%] |
| Cohort-disagreement norm | 0.011656 | 0.686 | [0.583, 0.788] | 62.5% | [54.4%, 70.3%] |

## Year split for leading candidates

| Feature | 2025 AUC / BAcc | 2026 AUC / BAcc |
|---|---:|---:|
| Position/account gap | 0.623 / 55.8% | 0.708 / 73.3% |
| Composite G | 0.599 / 55.8% | 0.701 / 71.7% |
| Cohort-disagreement norm | 0.615 / 53.8% | 0.728 / 70.0% |

The better aggregate scores are driven more by 2026 than 2025. This is a warning about regime dependence, not evidence of a stable invariant.

## Interpretation

1. The largest point estimate is the absolute path of the top-trader position/account disagreement feature (AUC 0.690; balanced accuracy 65.2%).
2. The composite G remains competitive (AUC 0.670; balanced accuracy 64.3%), but the decomposed position/account gap is slightly better in this sample.
3. This suggests that the difference between top-trader position ratio and top-trader account ratio deserves further research. It does not mean that top traders are intentionally positioning against their account count; the ratios are aggregate metrics and cannot identify individual motives or net directional flow.
4. 2025 results are weak across the leading features, while 2026 results are stronger. The signal is not demonstrated to be stationary.
5. Seven candidate features were compared without multiple-comparison correction. The best feature is selected after seeing these results and must be treated as hypothesis-generating.
6. This is still the same selected 82 matched pairs, not an independent event census. It distinguishes selected transition windows from matched controls, not live alert precision or trading returns.
7. Binance archive field mapping and earliest historical public availability remain uncertified; none of these features is PIT-approved.

## Decision

Do not activate G29 or choose long/short using these features. Carry forward the position/account disagreement path as the leading non-directional candidate for a fresh, continuous-sample study. The next acceptance test must use a new event census, rolling year-origin splits, multiple-comparison control, archive/REST reconciliation, historical earliest-availability evidence, and then an ablation against G28. No C-group backtest is authorized yet.

## Reproduction confirmation

The GitHub Actions run completed successfully. Round73 archive download and publisher-checksum verification passed, then Round73, Round74, Round75, and this Round76 script all completed and their JSON outputs were uploaded. The artifact output reproduces the local component metrics above. This confirms reproducible computation from the downloaded archives; it does not certify archive-to-REST field mapping or earliest historical availability.
