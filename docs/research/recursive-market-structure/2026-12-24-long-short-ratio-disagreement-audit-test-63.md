# Round 63 — Long/short ratio disagreement audit (execution gate)

Date: 2026-12-24  
Status: analysis harness committed; numeric experiment not yet executed

## Research question

Do the candidate Metrics fields for:
- `count_long_short_ratio` (candidate: global account long/short ratio),
- `count_toptrader_long_short_ratio` (candidate: top-trader account ratio),
- `sum_toptrader_long_short_ratio` (candidate: top-trader position ratio)

show systematic directional disagreement, and does that disagreement vary with BTC market state?

These are distinct concepts: all-account account counts, top-trader account counts, and top-trader position size. They must not be collapsed into a simplistic "retail versus whale" story.

## Work committed

- Analysis script: [`long_short_disagreement63.py`](../../../tools/research/long_short_disagreement63.py)
- Workflow: [`round63-long-short-disagreement.yml`](../../../.github/workflows/round63-long-short-disagreement.yml)
- Candidate archive dates: 2026-06-24, 2026-11-15, 2026-12-22.
- Each Metrics and 5m Kline ZIP is checked against the publisher's SHA256 file before parsing.
- Script calculates:
  - joint valid rows and timestamp uniqueness;
  - pairwise Pearson correlations of log ratios;
  - directional patterns relative to ratio=1 (long side > short side / short side > long side);
  - pattern changes through time;
  - exploratory association with trailing 1h BTC states (up/down/range);
  - price-state alignment sensitivity at -5m, 0m, and +5m offsets.
- Output includes source URLs, byte sizes, SHA256 values, and row-level candidate metrics CSV.

## Execution status and blocker

The script and workflow are committed to the research branch. The workflow has not produced a Round-63 artifact yet.

The workflow file is newly introduced on the PR branch. GitHub's pull-request workflow execution requires the workflow definition to be present on the base branch; the existing PR CI ran, but this new workflow did not. The workflow can be run after it is merged/enabled on the default branch or dispatched from an enabled workflow definition. No numeric Round-63 result is claimed.

## Interpretation rules

1. The three Metrics columns remain candidate mappings until official endpoint-level validation is available.
2. The top-trader account and position endpoints require API-key access; this experiment does not request, store, or bypass credentials.
3. Same-row co-movement is an archive-internal description, not proof of endpoint semantics.
4. The three timestamp offsets are sensitivity checks only. They do not certify observation time, aggregation window, or earliest public availability.
5. A ratio above 1 means long/short ratio above one; it is not a long-account percentage. If the long and short shares sum to one, the implied long share is R/(1+R), but that is a derived transformation.
6. Market-state differences are exploratory associations, not causality, psychology measurement, or a trading signal.

## Next gate

Run the committed workflow and inspect the JSON/CSV artifact. If the three candidate fields are not jointly present or timestamp semantics differ across sampled archive versions, stop before interpreting disagreement. If they pass this descriptive gate, expand across months and archive republication versions before any point-in-time model use.
