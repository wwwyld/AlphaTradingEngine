#!/usr/bin/env python3
"""Round 74: test whether the pre-transition crowd-composition change has directional sign."""
import csv, io, json, math, statistics, zipfile
from pathlib import Path
import ratio_gap_persistence_horizons72 as r72

ROOT = Path("/tmp/round73")
RESULTS = ROOT / "round73-results.json"
OUT = ROOT / "round74-signed-direction-results.json"
FIELDS = ["count_long_short_ratio", "count_toptrader_long_short_ratio",
          "sum_toptrader_long_short_ratio"]

def wilson(k, n, z=1.959963984540054):
    if n == 0:
        return None
    p = k / n
    den = 1 + z*z/n
    center = (p + z*z/(2*n)) / den
    half = z * math.sqrt(p*(1-p)/n + z*z/(4*n*n)) / den
    return [center-half, center+half]

def exact_mcnemar_p(event_only, control_only):
    n = event_only + control_only
    if n == 0:
        return None
    k = min(event_only, control_only)
    tail = sum(math.comb(n, i) for i in range(k+1)) / (2**n)
    return min(1.0, 2*tail)

def build_aligned_g(day):
    mn = f"BTCUSDT-metrics-{day}.zip"
    kn = f"BTCUSDT-5m-{day}.zip"
    mp, kp = ROOT/mn, ROOT/kn
    with zipfile.ZipFile(mp) as z:
        name = next(x for x in z.namelist() if x.endswith(".csv"))
        metrics = list(csv.DictReader(io.TextIOWrapper(z.open(name), encoding="utf-8-sig")))
    m = {}
    for row in metrics:
        try:
            t = r72.ts(row.get("create_time"))
            vals = [float(row[f]) for f in FIELDS]
            if t is not None and all(math.isfinite(v) and v > 0 for v in vals):
                m[t] = math.log(vals[2]) - 0.5*(math.log(vals[0])+math.log(vals[1]))
        except (ValueError, TypeError, KeyError):
            continue
    with zipfile.ZipFile(kp) as z:
        name = next(x for x in z.namelist() if x.endswith(".csv"))
        candles = list(csv.reader(io.TextIOWrapper(z.open(name), encoding="utf-8-sig")))
    k = []
    for row in candles:
        try:
            t, close = int(row[0]), float(row[4])
            if close > 0:
                k.append((t, close))
        except (ValueError, TypeError, IndexError):
            continue
    k.sort()
    closes = [v for _, v in k]
    states = {}
    for i, (t, close) in enumerate(k):
        if i < 12:
            continue
        ret = close/closes[i-12]-1
        state = "up" if ret > 0.005 else ("down" if ret < -0.005 else "range")
        states[t] = state
    return [{"t": t, "g": g, "state": states[t]}
            for t, g in sorted(m.items()) if t in states]

def main():
    if not RESULTS.exists():
        raise RuntimeError("Run Round 73 first; round73-results.json is missing")
    base = json.loads(RESULTS.read_text())
    all_pairs = []
    for day, daily in base["days"].items():
        if not daily["pairs"]:
            continue
        rows = build_aligned_g(day)
        for pair in daily["pairs"]:
            i, j = pair["event_i"], pair["control_i"]
            event_delta = rows[i-1]["g"] - rows[i-6]["g"]
            control_delta = rows[j-1]["g"] - rows[j-6]["g"]
            transition = pair["type"].split("->")[-1]
            event_hit = event_delta > 0 if transition == "up" else event_delta < 0
            control_hit = control_delta > 0 if transition == "up" else control_delta < 0
            all_pairs.append({
                "day": day, "type": pair["type"],
                "event_signed_delta": event_delta,
                "control_signed_delta": control_delta,
                "event_direction_hit": bool(event_hit),
                "control_direction_hit": bool(control_hit)
            })
    if len(all_pairs) != base["summary"]["matched_events"]:
        raise RuntimeError(f"Pair count mismatch: {len(all_pairs)} != {base['summary']['matched_events']}")
    n = len(all_pairs)
    eh = sum(x["event_direction_hit"] for x in all_pairs)
    ch = sum(x["control_direction_hit"] for x in all_pairs)
    both = sum(x["event_direction_hit"] and x["control_direction_hit"] for x in all_pairs)
    event_only = sum(x["event_direction_hit"] and not x["control_direction_hit"] for x in all_pairs)
    control_only = sum(not x["event_direction_hit"] and x["control_direction_hit"] for x in all_pairs)
    neither = sum(not x["event_direction_hit"] and not x["control_direction_hit"] for x in all_pairs)
    out = {
        "round": 74,
        "question": "Does the signed crowd-composition change in the 30m-to-5m pre-onset window point toward the subsequent up/down transition?",
        "feature": "G = log(sum_toptrader_long_short_ratio) - 0.5*(log(count_long_short_ratio)+log(count_toptrader_long_short_ratio)); signed delta = G[-5m] - G[-30m]",
        "n_matched_events": n,
        "event_direction_hits": eh,
        "event_direction_accuracy": eh/n if n else None,
        "event_direction_wilson_95ci": wilson(eh,n),
        "matched_control_direction_hits": ch,
        "matched_control_direction_accuracy": ch/n if n else None,
        "control_direction_wilson_95ci": wilson(ch,n),
        "paired_contingency": {"both_correct": both, "event_only_correct": event_only,
                               "control_only_correct": control_only, "both_wrong": neither},
        "exact_mcnemar_p_two_sided": exact_mcnemar_p(event_only, control_only),
        "by_transition": {},
        "by_year": {},
        "pairs": all_pairs,
        "interpretation": [
            "This is a signed-direction diagnostic on the same matched event sample, not an independent confirmation set.",
            "A sign hit is not a trade return and does not establish timing, calibration, or tradability.",
            "The event and control comparisons are paired; report the paired exact McNemar test.",
            "Historical earliest public availability remains uncertified, so this feature is not PIT-approved."
        ]
    }
    for typ in sorted(set(x["type"] for x in all_pairs)):
        ps = [x for x in all_pairs if x["type"] == typ]
        out["by_transition"][typ] = {
            "n": len(ps),
            "event_hits": sum(x["event_direction_hit"] for x in ps),
            "event_accuracy": sum(x["event_direction_hit"] for x in ps)/len(ps),
            "control_hits": sum(x["control_direction_hit"] for x in ps),
            "control_accuracy": sum(x["control_direction_hit"] for x in ps)/len(ps)
        }
    for year in sorted(set(x["day"][:4] for x in all_pairs)):
        ps = [x for x in all_pairs if x["day"].startswith(year)]
        out["by_year"][year] = {
            "n": len(ps),
            "event_hits": sum(x["event_direction_hit"] for x in ps),
            "event_accuracy": sum(x["event_direction_hit"] for x in ps)/len(ps),
            "control_hits": sum(x["control_direction_hit"] for x in ps),
            "control_accuracy": sum(x["control_direction_hit"] for x in ps)/len(ps)
        }
    OUT.write_text(json.dumps(out, indent=2))
    print(json.dumps({k:v for k,v in out.items() if k != "pairs"}, indent=2))

if __name__ == "__main__":
    main()
