#!/usr/bin/env python3
"""Validate Binance USD-M BTCUSDT 1m archives and emit native AlphaTradingEngine caches.

Fixed-duration bars are UTC epoch-aligned. Calendar bars are UTC calendar periods:
1w = Monday 00:00 through Sunday 23:59:59.999; 1M = calendar month.
Only complete calendar bars are emitted. Partial leading/trailing calendar bars are
counted in the manifest and excluded, never silently treated as complete.
"""
import csv
import glob
import json
import os
import zipfile
from datetime import datetime, timedelta, timezone

ROOT = "data/historical/binance_um/BTCUSDT/1m"
OUT = "data/historical/binance_um/BTCUSDT"
FIXED_INTERVALS = {
    "1m": 60_000,
    "5m": 5 * 60_000,
    "15m": 15 * 60_000,
    "30m": 30 * 60_000,
    "1h": 60 * 60_000,
    "4h": 4 * 60 * 60_000,
    "1d": 24 * 60 * 60_000,
}
CALENDAR_INTERVALS = ("1w", "1M")
INTERVALS = tuple(FIXED_INTERVALS) + CALENDAR_INTERVALS

archives = sorted(glob.glob(ROOT + "/BTCUSDT-1m-*.zip"))
if not archives:
    raise SystemExit("No BTCUSDT 1m archives found")

def calendar_bounds(ts_ms, interval):
    """Return UTC [start_ms, end_ms] for the calendar period containing ts_ms."""
    dt = datetime.fromtimestamp(ts_ms / 1000, timezone.utc)
    if interval == "1w":
        start_dt = datetime(dt.year, dt.month, dt.day, tzinfo=timezone.utc)
        start_dt -= timedelta(days=start_dt.weekday())
        end_dt = start_dt + timedelta(days=7) - timedelta(milliseconds=1)
    elif interval == "1M":
        start_dt = datetime(dt.year, dt.month, 1, tzinfo=timezone.utc)
        if dt.month == 12:
            next_dt = datetime(dt.year + 1, 1, 1, tzinfo=timezone.utc)
        else:
            next_dt = datetime(dt.year, dt.month + 1, 1, tzinfo=timezone.utc)
        end_dt = next_dt - timedelta(milliseconds=1)
    else:
        raise ValueError("unsupported calendar interval: " + interval)
    return int(start_dt.timestamp() * 1000), int(end_dt.timestamp() * 1000)

def bounds_for(ts_ms, interval):
    if interval in FIXED_INTERVALS:
        duration = FIXED_INTERVALS[interval]
        start = (ts_ms // duration) * duration
        return start, start + duration - 1
    return calendar_bounds(ts_ms, interval)

def validate_calendar_boundaries():
    cases = [
        # Monday starts the UTC week.
        (datetime(2024, 1, 1, 12, tzinfo=timezone.utc), "1w",
         datetime(2024, 1, 1, tzinfo=timezone.utc),
         datetime(2024, 1, 7, 23, 59, 59, 999000, tzinfo=timezone.utc)),
        # Sunday still belongs to the week that began the prior Monday.
        (datetime(2023, 12, 31, 23, 59, tzinfo=timezone.utc), "1w",
         datetime(2023, 12, 25, tzinfo=timezone.utc),
         datetime(2023, 12, 31, 23, 59, 59, 999000, tzinfo=timezone.utc)),
        # Leap-year February must end on February 29.
        (datetime(2024, 2, 29, 12, tzinfo=timezone.utc), "1M",
         datetime(2024, 2, 1, tzinfo=timezone.utc),
         datetime(2024, 2, 29, 23, 59, 59, 999000, tzinfo=timezone.utc)),
        # December must roll over to January of the next year.
        (datetime(2025, 12, 31, 12, tzinfo=timezone.utc), "1M",
         datetime(2025, 12, 1, tzinfo=timezone.utc),
         datetime(2025, 12, 31, 23, 59, 59, 999000, tzinfo=timezone.utc)),
    ]
    for instant, interval, expected_start, expected_end in cases:
        actual = calendar_bounds(int(instant.timestamp() * 1000), interval)
        expected = (
            int(expected_start.timestamp() * 1000),
            int(expected_end.timestamp() * 1000),
        )
        if actual != expected:
            raise SystemExit(f"Calendar boundary self-test failed: {interval}, {instant}")

validate_calendar_boundaries()

writers, files = {}, {}
for name in INTERVALS:
    path = os.path.join(OUT, "BTCUSDT_" + name + ".csv")
    f = open(path, "w", newline="")
    f.write("ALPHA_KLINES_V1\nBTCUSDT," + name + "\n")
    writers[name], files[name] = (f, csv.writer(f)), path

count, first, last = 0, None, None
buckets = {}
dropped_leading = {name: 0 for name in CALENDAR_INTERVALS}
dropped_trailing = {name: 0 for name in CALENDAR_INTERVALS}

def flush(name, bucket):
    start, op, hi, lo, cl, vol, close_time = bucket
    writers[name][1].writerow([
        start, close_time, format(op, ".15g"), format(hi, ".15g"),
        format(lo, ".15g"), format(cl, ".15g"), format(vol, ".15g")
    ])

def finish_bucket(name, bucket, is_final=False):
    if bucket is None:
        return
    expected_start, expected_end = bucket[0], bucket[7]
    observed_first, observed_close = bucket[8], bucket[6]
    complete = observed_first == expected_start and observed_close == expected_end
    if complete:
        flush(name, bucket[:7])
    elif name in CALENDAR_INTERVALS:
        if observed_first != expected_start:
            dropped_leading[name] += 1
        else:
            dropped_trailing[name] += 1
    else:
        label = "Last" if is_final else "Incomplete"
        raise SystemExit(f"{label} {name} aggregate at {expected_start}: "
                         f"first={observed_first}, close={observed_close}, expected_end={expected_end}")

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

                    for name in INTERVALS:
                        start, end = bounds_for(ts, name)
                        b = buckets.get(name)
                        if b is None or b[0] != start:
                            if b is not None:
                                finish_bucket(name, b)
                            # [start, O, H, L, C, volume, close_time,
                            #  expected_end, first_observed_open]
                            buckets[name] = [start, op, hi, lo, cl, vol,
                                             close_time, end, ts]
                        else:
                            b[2] = max(b[2], hi)
                            b[3] = min(b[3], lo)
                            b[4] = cl
                            b[5] += vol
                            b[6] = close_time
    for name in INTERVALS:
        finish_bucket(name, buckets.get(name), is_final=True)
finally:
    for f, _ in writers.values():
        f.close()

if count < 1_500_000:
    raise SystemExit(f"Insufficient 1m rows: {count}")

manifest_path = os.path.join(OUT, "derived-manifest.json")
manifest = {
    "source": "Binance Public Data Archive USD-M Futures",
    "symbol": "BTCUSDT",
    "source_interval": "1m",
    "row_count_1m": count,
    "first_open_time_ms": first,
    "last_open_time_ms": last,
    "first_open_time_utc": datetime.fromtimestamp(first / 1000, timezone.utc).isoformat(),
    "last_open_time_utc": datetime.fromtimestamp(last / 1000, timezone.utc).isoformat(),
    "continuity": "strict 60000ms between every source candle",
    "calendar_policy": {
        "timezone": "UTC",
        "1w": "Monday 00:00:00.000 through Sunday 23:59:59.999",
        "1M": "first calendar day 00:00:00.000 through last calendar day 23:59:59.999",
        "partial_leading_bars_dropped": dropped_leading,
        "partial_trailing_bars_dropped": dropped_trailing
    },
    "derived_files": {}
}
for name, path in files.items():
    manifest["derived_files"][name] = {
        "path": path,
        "bytes": os.path.getsize(path)
    }
with open(manifest_path, "w") as f:
    json.dump(manifest, f, indent=2)
    f.write("\n")
print(json.dumps(manifest, indent=2))
