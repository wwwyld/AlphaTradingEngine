# Round 78 — high-sensitivity operating-point test

Date: 2026-12-24
Workflow: [51619786823](https://github.com/yuanlongdong/AlphaTradingEngine/actions/runs/51619786823) — completed successfully.
Artifact: `g29-round78-operating-points-51619786823` (ID 17780989232).
Input: Round77 continuous-census artifact 17782195898.

## Question

Can the crowd-instability features become useful risk gates if we deliberately select thresholds for higher sensitivity, rather than maximizing Youden J?

## Design

- Training: 2024, 436 matched event/control pairs.
- Test: 2025–2026, 901 matched pairs across 529 dates.
- For each feature, choose the largest 2024 threshold that reaches target training sensitivity of 60%, 70%, 80%, or 90%.
- Freeze the threshold and evaluate sensitivity, specificity, and balanced accuracy on the later years.
- This reuses Round77's event/control pairs; it is a threshold operating-point analysis, not independent validation.

## Position/account gap

| Target sensitivity in 2024 | Frozen threshold | OOS sensitivity | OOS specificity | OOS balanced accuracy |
|---:|---:|---:|---:|---:|
| 60% | 0.010267 | 51.5% | 65.6% | 58.5% |
| 70% | 0.008377 | 63.5% | 54.7% | **59.1%** |
| 80% | 0.007159 | 72.0% | 46.3% | **59.2%** |
| 90% | 0.005344 | 82.0% | 31.2% | 56.6% |

The 80% sensitivity operating point catches more transition windows but flags a large share of matched stable controls. Balanced accuracy never exceeds 59.2%.

## Other candidate features

| Feature | Best OOS balanced accuracy across tested targets | Corresponding target |
|---|---:|---:|
| Position/account gap | 59.2% | 80% |
| Composite G | 58.5% | 70% |
| Cohort-disagreement norm | 58.7% | 60% |

No feature produces a useful sensitivity/specificity balance. Raising sensitivity mostly trades away specificity; it does not create a stronger detector.

## Decision

This operating-point sweep confirms the Round77 conclusion: the crowd path features do not currently justify a standalone transition-risk gate. Do not choose a production threshold from this sample and do not integrate G29 into G28. A future test would need independent continuous data, a fresh event census, PIT certification, and an actual G28 ablation measuring net P&L, drawdown, and missed profitable trades.

## Limitations

- The event/control sample is matched 1:1; specificity here is not population-wide specificity.
- Do not infer live alert precision from these metrics.
- The sample is mostly range→up/range→down; trend→range transitions are almost entirely unmatched.
- Historical earliest public availability and archive `create_time` to REST period-end semantics remain uncertified.
