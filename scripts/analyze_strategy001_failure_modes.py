#!/usr/bin/env python3
"""Forensic diagnostics for G29 Strategy001 stop losses and shared-slot opportunity cost.

This is post-backtest research only. It does not change or implement a trading strategy.
"""
import bisect
import csv
import os
from collections import defaultdict
from datetime import datetime, timezone

ROOT = "data/historical/binance_um/BTCUSDT"
REPORTS = "reports"
G9 = os.path.join(ROOT, "G9_matrix_breakout_only_trades.csv")
G29 = os.path.join(ROOT, "G29_strategy001_full_rules_original_short_original_grid_trades.csv")
MINUTE = os.path.join(ROOT, "BTCUSDT_1m.csv")

def read_csv(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f))

def load_minute(path):
    rows = []
    with open(path, newline="") as f:
        next(f)  # ALPHA_KLINES_V1
        next(f)  # BTCUSDT,1m
        for r in csv.reader(f):
            if len(r) < 7:
                continue
            rows.append((int(r[0]), float(r[2]), float(r[3]),
                         float(r[4]), float(r[5])))
    times = [r[0] for r in rows]
    if not rows or any(times[i] - times[i-1] != 60_000 for i in range(1, len(times))):
        raise SystemExit("1m cache is empty or not strictly continuous")
    return rows, times

def f(row, key):
    return float(row[key])

def active_at(intervals, t):
    return any(start <= t < end for start, end in intervals)

def merge_hours(intervals):
    if not intervals:
        return 0.0
    spans = sorted(intervals)
    start, end = spans[0]
    total = 0
    for a, b in spans[1:]:
        if a <= end:
            end = max(end, b)
        else:
            total += end - start
            start, end = a, b
    total += end - start
    return total / 3_600_000.0

def write_csv(path, rows):
    if not rows:
        raise SystemExit(f"no rows to write: {path}")
    with open(path, "w", newline="") as out:
        w = csv.DictWriter(out, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)

os.makedirs(REPORTS, exist_ok=True)
minute, minute_times = load_minute(MINUTE)
g9 = read_csv(G9)
g29 = read_csv(G29)

g29_longs = [x for x in g29 if x["sleeve"] == "trend" and x["side"] == "long"]
stops = [x for x in g29_longs if x["exit_reason"] == "stop_loss"]
if len(stops) != 28:
    print(f"WARNING: expected 28 G29 long stop losses, found {len(stops)}")

# Minute-level path reconstruction for each stop. The execution engine uses
# stop-first ordering when both barriers are touched in the same 1m candle.
stop_rows = []
for t in stops:
    entry = int(t["entry_time_ms"])
    exit_ = int(t["exit_time_ms"])
    ep = f(t, "entry_price")
    stop_price = f(t, "initial_stop_price")
    begin = bisect.bisect_right(minute_times, entry)
    finish = bisect.bisect_right(minute_times, exit_)
    path = minute[begin:finish]
    if not path:
        continue

    max_high = max(x[2] for x in path)
    min_low = min(x[3] for x in path)
    max_idx = max(range(len(path)), key=lambda i: path[i][2])
    max_time = path[max_idx][0]
    mfe_pct = max(0.0, (max_high / ep - 1.0) * 100.0)
    mae_pct = max(0.0, (1.0 - min_low / ep) * 100.0)
    after60 = [x for x in path if x[0] >= entry + 60 * 60_000]
    before60 = [x for x in path if x[0] < entry + 60 * 60_000]
    max_after60 = max((x[2] for x in after60), default=ep)
    max_before60 = max((x[2] for x in before60), default=ep)
    after60_pct = max(0.0, (max_after60 / ep - 1.0) * 100.0)
    before60_pct = max(0.0, (max_before60 / ep - 1.0) * 100.0)

    # Raw price thresholds are a conservative opportunity screen. The actual
    # engine solves ROI against fees, slippage and funding, so its required
    # raw price is higher than these values. Any missed raw threshold is
    # therefore definitively not an ROI exit; a raw touch is only a candidate.
    first_raw_hit = None
    first_raw_hit_tier = None
    ambiguous_same_bar = False
    for bar in path:
        held_min = max(0, (bar[0] - entry) // 60_000)
        roi = 0.05 if held_min < 20 else (0.04 if held_min < 30 else (0.03 if held_min < 60 else 0.01))
        raw_target = ep * (1.0 + roi)
        target_hit = bar[2] >= raw_target
        stop_hit = bar[3] <= stop_price
        if target_hit and stop_hit:
            ambiguous_same_bar = True
            continue
        if target_hit:
            first_raw_hit = bar[0]
            first_raw_hit_tier = roi * 100.0
            break

    stop_rows.append({
        "position_id": t["position_id"],
        "entry_time_utc": datetime.fromtimestamp(entry/1000, timezone.utc).isoformat(),
        "exit_time_utc": datetime.fromtimestamp(exit_/1000, timezone.utc).isoformat(),
        "hold_hours": round((exit_ - entry) / 3_600_000.0, 4),
        "entry_price": round(ep, 6),
        "exit_price": round(f(t, "exit_price"), 6),
        "net_pnl_usdt": round(f(t, "net_pnl_usdt"), 6),
        "mfe_pct_rebuilt_1m": round(mfe_pct, 6),
        "mae_pct_rebuilt_1m": round(mae_pct, 6),
        "mfe_time_utc": datetime.fromtimestamp(max_time/1000, timezone.utc).isoformat(),
        "mfe_time_minutes_after_entry": round((max_time-entry)/60_000.0, 2),
        "max_favorable_before_60m_pct": round(before60_pct, 6),
        "max_favorable_after_60m_pct": round(after60_pct, 6),
        "raw_roi_target_hit_before_stop": int(first_raw_hit is not None),
        "first_raw_roi_tier_pct": "" if first_raw_hit_tier is None else first_raw_hit_tier,
        "first_raw_roi_touch_utc": "" if first_raw_hit is None else datetime.fromtimestamp(first_raw_hit/1000, timezone.utc).isoformat(),
        "same_1m_bar_both_roi_and_stop_touched": int(ambiguous_same_bar),
        "exit_reason": t["exit_reason"]
    })

write_csv(os.path.join(REPORTS, "g29_stop_loss_path_diagnostics.csv"), stop_rows)

# Shared-account opportunity cost: compare actual executed entry timestamps.
g9_shorts = [x for x in g9 if x["sleeve"] == "trend" and x["side"] == "short"]
g29_shorts = [x for x in g29 if x["sleeve"] == "trend" and x["side"] == "short"]
g9_grid = [x for x in g9 if x["sleeve"] == "dynamic_grid"]
g29_grid = [x for x in g29 if x["sleeve"] == "dynamic_grid"]
g9_short_times = {int(x["entry_time_ms"]) for x in g9_shorts}
g29_short_times = {int(x["entry_time_ms"]) for x in g29_shorts}
g9_grid_times = {int(x["entry_time_ms"]) for x in g9_grid}
g29_grid_times = {int(x["entry_time_ms"]) for x in g29_grid}
long_intervals = [(int(x["entry_time_ms"]), int(x["exit_time_ms"])) for x in g29_longs]

def missed_rows(items, accepted_times):
    out = []
    for x in items:
        ts = int(x["entry_time_ms"])
        if ts in accepted_times:
            continue
        overlap = active_at(long_intervals, ts)
        out.append({
            "entry_time_ms": ts,
            "entry_time_utc": datetime.fromtimestamp(ts/1000, timezone.utc).isoformat(),
            "side": x["side"],
            "position_id": x["position_id"],
            "net_pnl_usdt_in_G9": round(f(x, "net_pnl_usdt"), 6),
            "overlapped_by_G29_trend_long": int(overlap),
            "exit_reason_in_G9": x["exit_reason"]
        })
    return out

missed_shorts = missed_rows(g9_shorts, g29_short_times)
missed_grid = missed_rows(g9_grid, g29_grid_times)
write_csv(os.path.join(REPORTS, "g29_missing_g9_short_entries.csv"), missed_shorts)
write_csv(os.path.join(REPORTS, "g29_missing_g9_grid_entries.csv"), missed_grid)

g29_only_shorts = [x for x in g29_shorts if int(x["entry_time_ms"]) not in g9_short_times]
g9_long_intervals = [(int(x["entry_time_ms"]), int(x["exit_time_ms"]))
                     for x in g9 if x["sleeve"] == "trend" and x["side"] == "long"]
new_short_overlap = sum(active_at(g9_long_intervals, int(x["entry_time_ms"])) for x in g29_only_shorts)

sum_hours = sum(b-a for a,b in long_intervals) / 3_600_000.0
union_hours = merge_hours(long_intervals)
stop_mfe = [float(x["mfe_pct_rebuilt_1m"]) for x in stop_rows]
stop_after60 = [float(x["max_favorable_after_60m_pct"]) for x in stop_rows]

def pnl(items, key="net_pnl_usdt"):
    return sum(f(x, key) for x in items)

short_overlap_count = sum(int(x["overlapped_by_G29_trend_long"]) for x in missed_shorts)
grid_overlap_count = sum(int(x["overlapped_by_G29_trend_long"]) for x in missed_grid)
short_overlap_pnl = sum(float(x["net_pnl_usdt_in_G9"]) for x in missed_shorts if x["overlapped_by_G29_trend_long"] == 1)
grid_overlap_pnl = sum(float(x["net_pnl_usdt_in_G9"]) for x in missed_grid if x["overlapped_by_G29_trend_long"] == 1)

summary = [
    "# G29 Strategy001 failure-mode diagnostics",
    "",
    "This report is computed from the full local 1m archive and the committed G9/G29 executed-trade ledgers.",
    "A missing G9 trade is a shadow baseline opportunity, not a guaranteed counterfactual fill in G29.",
    "Overlap with an active G29 long is evidence of shared-slot contention, not proof that every such order was rejected solely for that reason.",
    "",
    "## Stop-loss path reconstruction",
    f"- G29 long stop-loss trades analyzed: {len(stop_rows)}",
    f"- Aggregate stop-loss net PnL: {sum(float(x['net_pnl_usdt']) for x in stop_rows):.2f} USDT",
    f"- Stops with maximum favorable excursion >= 0.5%: {sum(x >= 0.5 for x in stop_mfe)}",
    f"- Stops with maximum favorable excursion >= 1.0%: {sum(x >= 1.0 for x in stop_mfe)}",
    f"- Stops with maximum favorable excursion >= 2.0%: {sum(x >= 2.0 for x in stop_mfe)}",
    f"- Stops whose post-60m maximum favorable excursion >= 1.0%: {sum(x >= 1.0 for x in stop_after60)}",
    f"- Stops with a raw ROI-tier touch before the stop (excluding same-bar ambiguity): {sum(int(x['raw_roi_target_hit_before_stop']) for x in stop_rows)}",
    f"- Same 1m bar touched both a raw ROI tier and stop: {sum(int(x['same_1m_bar_both_roi_and_stop_touched']) for x in stop_rows)}",
    "- Raw ROI-tier touches are only candidate hits; actual engine thresholds are higher after fees, slippage and funding.",
    "",
    "## Shared-account opportunity-cost evidence",
    f"- G9 baseline trend shorts: {len(g9_shorts)}; G29 trend shorts: {len(g29_shorts)}",
    f"- G9 short entries absent from G29: {len(missed_shorts)}",
    f"- Of those missing G9 shorts, entries occurred during an active G29 long: {short_overlap_count} ({(100*short_overlap_count/len(missed_shorts) if missed_shorts else 0):.1f}%)",
    f"- G9 net PnL on those overlapped missing shorts: {short_overlap_pnl:.2f} USDT",
    f"- G9 baseline dynamic-grid trades: {len(g9_grid)}; G29 grid trades: {len(g29_grid)}",
    f"- G9 grid entries absent from G29: {len(missed_grid)}",
    f"- Of those missing grid entries, entries occurred during an active G29 long: {grid_overlap_count} ({(100*grid_overlap_count/len(missed_grid) if missed_grid else 0):.1f}%)",
    f"- G9 net PnL on those overlapped missing grid trades: {grid_overlap_pnl:.2f} USDT",
    f"- G29-only short entries not present in G9: {len(g29_only_shorts)}; their net PnL: {pnl(g29_only_shorts):.2f} USDT",
    f"- G29-only shorts overlapping an active G9 long: {new_short_overlap}",
    f"- G29 long total summed holding time: {sum_hours:.1f} hours; union of occupied time: {union_hours:.1f} hours",
    "",
    "## Interpretation limits",
    "- The baseline PnL of missing trades is not added to G29 equity; it is a shadow ledger used to estimate opportunity cost.",
    "- Trade-ledger entry-time matching is exact at 1m resolution. New or missing entries can also reflect path-dependent shared equity, pending orders and sizing constraints.",
    "- This analysis does not alter strategy rules and does not enable live trading.",
]
with open(os.path.join(REPORTS, "g29_failure_mode_summary.md"), "w") as out:
    out.write("\n".join(summary) + "\n")
print("\n".join(summary))
