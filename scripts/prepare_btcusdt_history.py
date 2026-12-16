#!/usr/bin/env python3
"""Validate Binance USD-M BTCUSDT 1m archives and emit native AlphaTradingEngine caches."""
import csv, glob, json, os, sys, zipfile
from datetime import datetime, timezone

ROOT = "data/historical/binance_um/BTCUSDT/1m"
OUT = "data/historical/binance_um/BTCUSDT"
INTERVALS = {"1m": 60_000, "5m": 5 * 60_000, "15m": 15 * 60_000, "30m": 30 * 60_000, "1h": 60 * 60_000, "4h": 4 * 60 * 60_000, "1d": 24 * 60 * 60_000}
archives = sorted(glob.glob(ROOT + "/BTCUSDT-1m-*.zip"))
if not archives:
    raise SystemExit("No BTCUSDT 1m archives found")

writers, files = {}, {}
for name in INTERVALS:
    path = os.path.join(OUT, "BTCUSDT_" + name + ".csv")
    f = open(path, "w", newline="")
    f.write("ALPHA_KLINES_V1\nBTCUSDT," + name + "\n")
    writers[name], files[name] = (f, csv.writer(f)), path

count, first, last = 0, None, None
buckets = {}
def flush(name, bucket):
    if bucket is None:
        return
    start, op, hi, lo, cl, vol, close_time = bucket
    writers[name][1].writerow([start, close_time, format(op, ".15g"),
        format(hi, ".15g"), format(lo, ".15g"), format(cl, ".15g"), format(vol, ".15g")])

try:
    for archive in archives:
        with zipfile.ZipFile(archive) as z:
            csv_names = [n for n in z.namelist() if n.endswith(".csv")]
            if len(csv_names) != 1:
                raise SystemExit(f"Expected exactly one CSV in {archive}")
            with z.open(csv_names[0]) as raw:
                for row in csv.reader(line.decode("utf-8") for line in raw):
                    if not row or row[0].strip().lower().replace(" ", "_") == "open_time":
                        continue
                    if len(row) < 7:
                        raise SystemExit(f"Malformed row in {archive}")
                    ts = int(row[0])
                    if last is not None and ts - last != 60_000:
                        raise SystemExit(f"1m continuity failure: prev={last}, current={ts}, delta={ts-last}")
                    if first is None:
                        first = ts
                    last, count = ts, count + 1
                    op, hi, lo, cl, vol = map(float, row[1:6])
                    close_time = int(row[6])
                    if close_time != ts + 59_999:
                        raise SystemExit(f"Invalid 1m close time: {ts}")
                    for name, duration in INTERVALS.items():
                        start = (ts // duration) * duration
                        b = buckets.get(name)
                        if b is None or b[0] != start:
                            if b is not None:
                                if b[6] != b[0] + duration - 1:
                                    raise SystemExit(f"Incomplete {name} aggregate at {b[0]}")
                                flush(name, b)
                            buckets[name] = [start, op, hi, lo, cl, vol, close_time]
                        else:
                            b[2] = max(b[2], hi)
                            b[3] = min(b[3], lo)
                            b[4] = cl
                            b[5] += vol
                            b[6] = close_time
    for name, duration in INTERVALS.items():
        b = buckets.get(name)
        if b is not None:
            if b[6] != b[0] + duration - 1:
                raise SystemExit(f"Last {name} aggregate is incomplete at {b[0]}")
            flush(name, b)
finally:
    for f, _ in writers.values():
        f.close()

if count < 1_500_000:
    raise SystemExit(f"Insufficient 1m rows: {count}")
manifest_path = os.path.join(OUT, "derived-manifest.json")
manifest = {
    "source": "Binance Public Data Archive USD-M Futures",
    "symbol": "BTCUSDT", "source_interval": "1m",
    "row_count_1m": count,
    "first_open_time_ms": first, "last_open_time_ms": last,
    "first_open_time_utc": datetime.fromtimestamp(first/1000, timezone.utc).isoformat(),
    "last_open_time_utc": datetime.fromtimestamp(last/1000, timezone.utc).isoformat(),
    "continuity": "strict 60000ms between every source candle",
    "derived_files": {}
}
for name, path in files.items():
    manifest["derived_files"][name] = {"path": path, "bytes": os.path.getsize(path)}
with open(manifest_path, "w") as f:
    json.dump(manifest, f, indent=2)
    f.write("\n")
print(json.dumps(manifest, indent=2))
