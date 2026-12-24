# Round 22 — Temporal leakage audit of cross-cohort calibration transfer

Date: 2026-12-24  
Branch: `research/recursive-market-structure`  
Scope: source-code audit and leakage-safe replacement implementation for Round 20.

## Main finding: Round-20 calibration maturity was not enforced

The Round-20 script creates quarter-wise out-of-fold calibration predictions from the prior calendar year. Each quarter's base model is trained only on events starting before that quarter minus 30 days. That part is chronologically ordered.

However, after concatenating the four calibration quarters, the script passes all rows directly to `get_offsets()`. It does not require each calibration event's 30-day outcome window to have completed before the following test year begins.

For example, while testing 2025, an event starting in late December 2024 can contribute daily rows whose 24-hour outcomes are observed in January 2025. Those labels overlap the target year. The same issue exists for the 2025-to-2026 transfer. This is a temporal leakage risk in the calibration layer even though the base model's train/test split uses a 30-day event-start purge.

This is material: the calibration offsets are estimated using outcomes that would not yet have been known at the test-year boundary. The Round-20 transfer metrics therefore cannot be treated as clean forward-time evidence until recomputed.

## Corrected timing rule

The replacement `cohort_transfer22.py` keeps the quarter-wise OOF calibration prediction construction, then applies two separate requirements before fitting any calibration offset:

1. The full event outcome window must mature before the test period's purge boundary: `event_start + 30 days < test_start - 30 days`.
2. The base-model training set still requires `event_start < test_start - 30 days`.

This is intentionally conservative. It creates a 30-day label-maturity buffer and an additional 30-day event-start purge before the test period. The script writes an explicit time-audit CSV and asserts the maximum calibration label-end timestamp is before the maturity cutoff.

The corrected script also increases paired whole-event bootstrap repetitions to 2,000 by default. It resamples complete event clusters and recomputes the corrected predictions on each selected cluster draw.

## Important scope correction

This round does not claim new numerical transfer results: the exact Round-09 generated daily panel is still not present in the downloaded G40 artifact or committed repository tree. The H2 event manifest is committed, but it is not a substitute for the complete sampled control panel and its daily risk rows.

The previous Round-20 numerical transfer results are retained as historical exploratory outputs, but their strict out-of-time interpretation is suspended pending a rerun with the exact panel or a clearly labelled fresh replication.

## Deliverables

- `tools/research/cohort_transfer22.py`: corrected, leakage-guarded implementation.
- This report: documents the discovered issue, correction, and current evidence status.

## Next step

Run the corrected script against the exact Round-09 panel if recovered. Otherwise deterministically rebuild a fresh panel from the raw 1m bars and committed H2 manifest, label it as a new replication, and rerun H2-to-control and control-to-H2 transfer with whole-event uncertainty.

No strategy code is changed. No directional forecast or trading signal is claimed.
