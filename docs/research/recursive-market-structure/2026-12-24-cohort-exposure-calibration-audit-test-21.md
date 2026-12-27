# Round 21 — Audit of H2/control calibration-transfer interpretation

Date: 2026-12-24  
Branch: `research/recursive-market-structure`  
Scope: code and estimand audit of Rounds 17–20; no event labels or strategy code changed.  
Diagnostic script: `tools/research/cohort_exposure_audit21.py`

## Why this audit is necessary

Round 20 reported asymmetric transfer between H2 and ordinary control cohorts. Before interpreting that asymmetry as a difference in market structure, we need to check whether the two cohorts have different exposure composition and whether the calibration target is being described correctly.

The round-20 calibration computes prevalence and distance-band residuals from **daily risk rows**. This is not automatically wrong: the target is a next-24h hazard conditional on still being at risk, so each row is one unit of exposure. However, events with longer at-risk lifetimes contribute more rows and therefore more weight to the fitted calibration correction.

That produces a precise estimand:

- Row-weighted calibration estimates the average error over all observed at-risk days.
- Equal-event calibration estimates the average of event-level error summaries, giving a short event and a long event equal total weight.

These are different questions. The first is appropriate for per-day operational hazard; the second is useful for asking whether a cohort-level result is dominated by a small number of long-lived events. They must be reported side by side, not conflated.

## Findings from code inspection

1. **Round 20 uses row-weighted calibration offsets.** Its global and distance-band prevalence corrections use `mean(y)` and `mean(p_oof)` over daily rows. The shrinkage support count uses unique event count, but the estimated residual itself remains row-weighted.
2. **The event-cluster bootstrap does not remove exposure weighting.** Resampling whole events preserves within-event dependence when estimating uncertainty, but each selected event still contributes all its daily rows. It does not turn the point estimate into an equal-event estimand.
3. **The reported transfer is not evidence of causal or intrinsic H2 superiority.** The calibration source and target cohorts are selected from the same BTC history. H2-only calibration transferring to controls may reflect a useful shared distance correction, but cohort composition, event age, duration, and calendar clustering remain possible explanations.
4. **The Round-20 bootstrap used 100 replicates.** Its intervals are diagnostic and should not be treated as high-resolution uncertainty estimates, especially with 23 test events per cohort in 2026.
5. **The underlying target remains daily first-passage hazard.** It is not event-level probability of eventual parent break, nor future price direction.

## Diagnostic added

`cohort_exposure_audit21.py` reads the exact Round-09 daily panel and emits:

- per-event exposure duration and contribution share;
- cohort summaries comparing row-weighted and equal-event outcome rates;
- distance-band summaries under both weightings;
- nearest H2/control event-start time gaps as a descriptive temporal-overlap diagnostic.

The script intentionally does not claim that equal-event weighting is the correct operational objective. It is a sensitivity audit to reveal whether transfer conclusions depend on long-lived event clusters.

## Quantitative status

The original raw 1m artifact was re-downloaded and inspected in this pass (artifact 17666118759, `g40-baseline.zip`). It contains 10 files, including `G40_price_bars_1m.csv`, but does not contain `control_sample09_panel.csv`. A repository tree audit also confirms that the exact panel and the Round-09 control-sampling script are not committed on this branch. The H2 event manifest exists, but the original control draw cannot be reconstructed exactly from the recorded seed and summary constraints alone because the full candidate-frame construction and random sampling implementation were not preserved. Therefore the diagnostic script has **not** been run on the original panel, and this report claims no new numeric re-analysis. Re-drawing controls from the raw bars would create a new cohort and must be labelled as a fresh replication, not an exact reproduction of Round 20.

## What can currently be concluded

- Rounds 18–19 support a low-complexity distance-conditional calibration candidate for the **row-level daily hazard**.
- Round 20 suggests transfer asymmetry, but does not yet establish that H2 has an intrinsically more portable structural law.
- The next valid step is to rerun the cohort-transfer comparison with both row-weighted and equal-event calibration summaries, report event-duration distributions, and increase whole-event bootstrap repetitions (at least 2,000).
- Only after this audit should we test whether event age, prior-day regime, direction, and volatility explain the remaining H2/control residual gap.

No strategy code is changed. No trading signal, direction forecast, or profitability claim is made.
