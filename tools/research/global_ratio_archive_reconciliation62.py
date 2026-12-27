#!/usr/bin/env python3
"""Round 62: reconcile public global long/short account ratio REST data to Metrics archive."""
import csv, io, json, math, zipfile
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path("/tmp/round62")
DAY = (ROOT / "selected_day.txt").read_text().strip() if (ROOT / "selected_day.txt").exists() else "unknown"
ARCHIVE = ROOT / f"BTCUSDT-metrics-{DAY}.zip"
API_JSON = ROOT / "global_ratio_api.json"
API_META = ROOT / "api_http_status.txt"

def parse_time(value):
    s = str(value).strip()
    try:
        if s.isdigit():
            return int(s)
        dt = datetime.fromisoformat(s.replace("Z", "+00:00"))
        if dt.tzinfo is None:
            dt = dt.replace(tzinfo=timezone.utc)
        return int(dt.timestamp() * 1000)
    except Exception:
        return None

def read_metrics():
    with zipfile.ZipFile(ARCHIVE) as z:
        names = [n for n in z.namelist() if n.lower().endswith(".csv")]
        if len(names) != 1:
            raise RuntimeError(f"expected one CSV in archive, got {names}")
        rows = list(csv.DictReader(io.TextIOWrapper(z.open(names[0]), encoding="utf-8-sig")))
    return rows

def main():
    out = {"round": 62, "date": DAY, "scope": "one-day public global account ratio reconciliation",
           "archive_rows": 0, "api_rows": 0, "api_http_status": None}
    if API_META.exists():
        out["api_http_status"] = API_META.read_text().strip()
    rows = read_metrics()
    out["archive_rows"] = len(rows)
    required = {"create_time", "count_long_short_ratio"}
    if not rows or not required.issubset(rows[0]):
        raise RuntimeError(f"archive schema missing {required - set(rows[0] if rows else [])}")
    archive = []
    for r in rows:
        t = parse_time(r["create_time"])
        try: v = float(r["count_long_short_ratio"])
        except Exception: continue
        if t is not None and math.isfinite(v):
            archive.append((t, v))
    out["archive_valid_rows"] = len(archive)
    vals = sorted(v for _, v in archive)
    times = sorted(t for t, _ in archive)
    gaps = [b - a for a, b in zip(times, times[1:])]
    from collections import Counter
    freq = Counter(times)
    out["archive_field_diagnostics"] = {
        "min_ratio": min(vals) if vals else None,
        "median_ratio": vals[len(vals)//2] if vals else None,
        "max_ratio": max(vals) if vals else None,
        "nonpositive_values": sum(v <= 0 for v in vals),
        "duplicate_timestamps": sum(n - 1 for n in freq.values() if n > 1),
        "unique_timestamps": len(freq),
        "interval_5m_count": sum(g == 300000 for g in gaps),
        "interval_other_count": sum(g != 300000 for g in gaps),
        "interval_min_ms": min(gaps) if gaps else None,
        "interval_max_ms": max(gaps) if gaps else None,
        "implied_long_account_share_min": min(v/(1+v) for v in vals if v > 0) if any(v > 0 for v in vals) else None,
        "implied_long_account_share_max": max(v/(1+v) for v in vals if v > 0) if any(v > 0 for v in vals) else None
    }
    if not API_JSON.exists() or API_JSON.stat().st_size == 0:
        out["status"] = "api_unavailable"
        out["decision"] = "No archive-to-REST conclusion; preserve archive-only audit."
        print(json.dumps(out, indent=2))
        return
    try:
        api = json.loads(API_JSON.read_text())
    except Exception as e:
        out["status"] = "api_response_not_json"
        out["api_parse_error"] = str(e)
        print(json.dumps(out, indent=2)); return
    if not isinstance(api, list):
        out["status"] = "api_error_payload"
        out["api_payload_preview"] = str(api)[:500]
        print(json.dumps(out, indent=2)); return
    out["api_rows"] = len(api)
    api_valid = []
    component_checks = []
    for r in api:
        try:
            t = int(r["timestamp"])
            ratio = float(r["longShortRatio"])
            long_a = float(r["longAccount"])
            short_a = float(r["shortAccount"])
            component_checks.append({
                "sum_abs_error": abs(long_a + short_a - 1.0),
                "quotient_abs_error": abs(ratio - long_a / short_a) if short_a else None
            })
            api_valid.append((t, ratio))
        except Exception:
            continue
    out["api_valid_rows"] = len(api_valid)
    out["component_consistency"] = {
        "max_abs_error_long_plus_short_minus_one": max((x["sum_abs_error"] for x in component_checks), default=None),
        "max_abs_error_ratio_minus_long_over_short": max((x["quotient_abs_error"] for x in component_checks if x["quotient_abs_error"] is not None), default=None)
    }
    if not api_valid:
        out["status"] = "api_no_valid_rows"
        print(json.dumps(out, indent=2)); return
    # Offset means API timestamp minus archive create_time. Positive offset means
    # API's period-end timestamp occurs later than the archive label.
    offsets = []
    for offset in range(-900000, 900001, 300000):
        amap = {t + offset: v for t, v in archive}
        pairs = [(amap[t], v) for t, v in api_valid if t in amap]
        if not pairs:
            offsets.append({"api_minus_archive_ms": offset, "n": 0})
            continue
        errors = [abs(math.log(max(a, 1e-15) / max(b, 1e-15))) for a, b in pairs if a > 0 and b > 0]
        exact = sum(1 for a, b in pairs if round(a, 4) == round(b, 4))
        offsets.append({
            "api_minus_archive_ms": offset, "n": len(pairs),
            "rounded_4dp_equal": exact,
            "mean_abs_log_error": sum(errors) / len(errors) if errors else None,
            "median_abs_log_error": sorted(errors)[len(errors)//2] if errors else None
        })
    out["offset_comparison"] = offsets
    viable = [x for x in offsets if x["n"] > 0]
    best = min(viable, key=lambda x: (x.get("mean_abs_log_error", float("inf")), -x["n"])) if viable else None
    out["best_overlap_offset_descriptive_only"] = best
    out["status"] = "comparison_complete" if viable else "no_timestamp_overlap"
    out["decision"] = "A one-day current-object comparison is not historical certification or earliest-availability proof."
    print(json.dumps(out, indent=2))

if __name__ == "__main__":
    main()
