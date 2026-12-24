#!/usr/bin/env python3
"""Compare recent Binance Vision Metrics archive ratios with official UM Futures data REST endpoints.

Round 1 is deliberately limited to two recent dates within the REST endpoint history window.
"""
import csv, io, json, math, os, time, urllib.error, urllib.parse, urllib.request, zipfile, hashlib
from datetime import datetime, timezone, timedelta
from pathlib import Path

BASE = "https://data.binance.vision/data/futures/um/daily/metrics/BTCUSDT"
REST = "https://fapi.binance.com/futures/data"
DAYS = ["2026-12-15", "2026-12-17"]
MAP = {
    "count_long_short_ratio": ("globalLongShortAccountRatio", "global_account"),
    "count_toptrader_long_short_ratio": ("topLongShortAccountRatio", "top_account"),
    "sum_toptrader_long_short_ratio": ("topLongShortPositionRatio", "top_position"),
}

class RestAccessBlocked(RuntimeError):
    def __init__(self, status, detail):
        super().__init__(detail)
        self.status = status

def get(url, requires_api_key=False):
    headers = {"User-Agent": "AlphaTradingEngine-G29-PIT-audit/1.0"}
    if requires_api_key:
        api_key = os.environ.get("BINANCE_API_KEY", "").strip()
        if not api_key:
            raise RestAccessBlocked("missing_api_key", "BINANCE_API_KEY secret is not configured for top-trader REST endpoints")
        headers["X-MBX-APIKEY"] = api_key
    req = urllib.request.Request(url, headers=headers)
    try:
        with urllib.request.urlopen(req, timeout=45) as r:
            return r.read()
    except urllib.error.HTTPError as exc:
        if exc.code == 451:
            raise RestAccessBlocked("blocked_by_region", "Official Binance REST returned HTTP 451 from this runner region") from exc
        if exc.code in (401, 403):
            raise RestAccessBlocked("api_key_rejected", f"Official Binance REST rejected top-trader API key (HTTP {exc.code})") from exc
        raise

def ts(value):
    if str(value).isdigit():
        return int(value)
    dt = datetime.fromisoformat(str(value).replace("Z", "+00:00"))
    if dt.tzinfo is None:
        dt = dt.replace(tzinfo=timezone.utc)
    return int(dt.timestamp() * 1000)

def main():
    out = {"method": "archive-to-official-rest-row-level-ratio-reconciliation",
           "symbol": "BTCUSDT", "period": "5m", "days": {}, "limitations": [
               "A successful value/timestamp match validates recent archive field semantics only.",
               "It does not establish the historical earliest time each observation became publicly available.",
               "It does not certify the same mapping for every historical year until additional date strata are tested."
           ]}
    for day in DAYS:
        name = f"BTCUSDT-metrics-{day}.zip"
        url = f"{BASE}/{name}"
        archive = get(url)
        checksum = get(url + ".CHECKSUM").decode().strip().split()[0].lower()
        actual = hashlib.sha256(archive).hexdigest()
        if actual != checksum:
            raise RuntimeError(f"Publisher checksum mismatch for {day}")
        with zipfile.ZipFile(io.BytesIO(archive)) as z:
            csv_name = next(n for n in z.namelist() if n.endswith(".csv"))
            rows = list(csv.DictReader(io.TextIOWrapper(z.open(csv_name), encoding="utf-8-sig")))
        archive_by_ts = {}
        for row in rows:
            try:
                t = ts(row["create_time"])
                vals = {field: float(row[field]) for field in MAP}
                if all(math.isfinite(v) and v > 0 for v in vals.values()):
                    archive_by_ts[t] = vals
            except (KeyError, ValueError, TypeError):
                continue
        dt = datetime.fromisoformat(day).replace(tzinfo=timezone.utc)
        start = int(dt.timestamp() * 1000)
        end = int((dt + timedelta(days=1)).timestamp() * 1000) - 1
        day_result = {"archive_sha256": actual, "archive_rows": len(archive_by_ts), "metrics": {}}
        for archive_field, (endpoint, label) in MAP.items():
            params = urllib.parse.urlencode({"symbol": "BTCUSDT", "period": "5m",
                                             "startTime": start, "endTime": end, "limit": 500})
            rest_url = f"{REST}/{endpoint}?{params}"
            try:
                payload = json.loads(get(rest_url, requires_api_key=endpoint != "globalLongShortAccountRatio"))
            except RestAccessBlocked as exc:
                day_result["metrics"][archive_field] = {
                    "label": label, "endpoint": endpoint,
                    "status": exc.status, "detail": str(exc)
                }
                day_result["all_three_metrics_pass"] = False
                out["days"][day] = day_result
                out["status"] = exc.status
                out["all_selected_dates_pass"] = False
                Path("/tmp/g29-archive-rest-audit").mkdir(parents=True, exist_ok=True)
                Path("/tmp/g29-archive-rest-audit/archive-rest-audit.json").write_text(json.dumps(out, indent=2))
                print(json.dumps(out, indent=2))
                return
            rest_by_ts = {int(x["timestamp"]): float(x["longShortRatio"]) for x in payload}
            common = sorted(set(archive_by_ts) & set(rest_by_ts))
            diffs = [abs(archive_by_ts[t][archive_field] - rest_by_ts[t]) for t in common]
            missing_archive = len(set(rest_by_ts) - set(archive_by_ts))
            missing_rest = len(set(archive_by_ts) - set(rest_by_ts))
            max_diff = max(diffs) if diffs else None
            exactish = sum(d <= 1e-10 for d in diffs)
            result = {"label": label, "endpoint": endpoint, "archive_rows": len(archive_by_ts),
                      "rest_rows": len(rest_by_ts), "matched_timestamps": len(common),
                      "missing_archive_timestamps": missing_archive,
                      "missing_rest_timestamps": missing_rest,
                      "ratio_matches_abs_error_le_1e-10": exactish,
                      "max_abs_ratio_error": max_diff,
                      "timestamp_match": len(common) > 0 and missing_archive == 0 and missing_rest == 0,
                      "ratio_match": len(common) > 0 and exactish == len(common)}
            day_result["metrics"][archive_field] = result
            if not result["timestamp_match"] or not result["ratio_match"]:
                out["days"][day] = day_result
                raise RuntimeError("Archive/REST mismatch: " + json.dumps({"day": day, "field": archive_field, "result": result}))
            time.sleep(0.15)
        day_result["all_three_metrics_pass"] = True
        out["days"][day] = day_result
        print(json.dumps({"day": day, "result": day_result}, sort_keys=True))
    out["status"] = "pass" if len(out["days"]) == len(DAYS) and all(x["all_three_metrics_pass"] for x in out["days"].values()) else "incomplete"
    out["all_selected_dates_pass"] = out["status"] == "pass"
    Path("/tmp/g29-archive-rest-audit").mkdir(parents=True, exist_ok=True)
    Path("/tmp/g29-archive-rest-audit/archive-rest-audit.json").write_text(json.dumps(out, indent=2))
    print(json.dumps(out, indent=2))
if __name__ == "__main__":
    main()
