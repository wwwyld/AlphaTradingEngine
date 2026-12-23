#!/usr/bin/env python3
"""Build a timeline-aligned 1m Binance USD-M BTCUSDT mark-price cache.

Canonical monthly archives are preferred. Missing official rows are never
interpolated: a non-price placeholder preserves the cache timeline and a gap
manifest lets G40 reject any position exposed during those minutes. The
backtest itself remains fully offline and consumes only the generated cache.
"""
import csv
import datetime
import glob
import hashlib
import io
import json
import os
import time
import urllib.parse
import urllib.request
import zipfile

ROOT = "data/historical/binance_um/BTCUSDT/markPriceKlines/1m"
OUT = "data/historical/binance_um/BTCUSDT/BTCUSDT_markPrice_1m.csv"
API_HOSTS = [
    "https://fapi.binance.com", "https://fapi1.binance.com",
    "https://fapi2.binance.com", "https://fapi3.binance.com",
    "https://fapi4.binance.com"
]
DATA_DAILY = "https://data.binance.vision/data/futures/um/daily/markPriceKlines/BTCUSDT/1m"
def archive_period(path):
    return os.path.basename(path)[len("BTCUSDT-1m-"):-len(".zip")]

# Process monthly archives first, then daily archives as supplements. A monthly
# archive can itself omit an entire day; duplicate daily rows are skipped later.
archives = sorted(
    glob.glob(ROOT + "/BTCUSDT-1m-*.zip"),
    key=lambda p: (archive_period(p)[:7],
                   0 if len(archive_period(p)) == 7 else 1,
                   archive_period(p)))
if not archives:
    raise SystemExit("No BTCUSDT mark-price 1m archives found")

def fetch_gap(start_ms, end_ms):
    """Repair a bounded gap from daily archives, then alternate public API hosts."""
    expected = list(range(start_ms, end_ms + 1, 60000))
    if not expected or expected[-1] != end_ms or len(expected) > 1440:
        raise SystemExit(
            f"Mark-price archive gap too large or misaligned (maximum one UTC day): {start_ms}..{end_ms}")

    by_time = {}
    day_starts = sorted({ts - ts % 86400000 for ts in expected})
    daily_errors = []
    daily_observed = {}
    for day_start in day_starts:
        day = datetime.datetime.fromtimestamp(
            day_start / 1000, datetime.timezone.utc).strftime("%Y-%m-%d")
        url = f"{DATA_DAILY}/BTCUSDT-1m-{day}.zip"
        try:
            local_archive = os.path.join(ROOT, f"BTCUSDT-1m-{day}.zip")
            if os.path.isfile(local_archive):
                with open(local_archive, "rb") as source:
                    archive_bytes = source.read()
                checksum_path = local_archive + ".CHECKSUM"
                with open(checksum_path, "r", encoding="utf-8") as source:
                    expected_sha256 = source.read().split()[0]
            else:
                request = urllib.request.Request(
                    url, headers={"User-Agent": "AlphaTradingEngine-G40/1.0"})
                with urllib.request.urlopen(request, timeout=30) as response:
                    archive_bytes = response.read()
                checksum_request = urllib.request.Request(
                    url + ".CHECKSUM",
                    headers={"User-Agent": "AlphaTradingEngine-G40/1.0"})
                with urllib.request.urlopen(checksum_request, timeout=30) as response:
                    expected_sha256 = response.read().decode("utf-8").split()[0]
            actual_sha256 = hashlib.sha256(archive_bytes).hexdigest()
            if actual_sha256.lower() != expected_sha256.lower():
                raise ValueError(f"daily archive SHA256 mismatch for {day}")
            with zipfile.ZipFile(io.BytesIO(archive_bytes)) as z:
                names = [n for n in z.namelist() if n.endswith(".csv")]
                if len(names) != 1:
                    raise ValueError("daily archive must contain exactly one CSV")
                observed = []
                with z.open(names[0]) as raw:
                    for row in csv.reader(line.decode("utf-8") for line in raw):
                        if not row or row[0].strip().lower().replace(" ", "_") == "open_time":
                            continue
                        if len(row) < 7:
                            raise ValueError("malformed daily mark-price row")
                        ts = int(row[0])
                        observed.append(ts)
                        if ts not in expected:
                            continue
                        close_time = int(row[6])
                        values = list(map(float, row[1:5]))
                        if close_time != ts + 59999 or not all(v > 0 for v in values):
                            raise ValueError(f"invalid daily repair candle at {ts}")
                        by_time[ts] = [ts, close_time] + values + [0.0]
                daily_observed[day] = (len(observed), min(observed) if observed else None,
                                       max(observed) if observed else None)
        except Exception as exc:
            daily_errors.append(f"{day}: {exc}")

    if sorted(by_time) != expected:
        print(f"mark_gap_daily_archive_diagnostics={daily_observed}")
        print(f"mark_gap_expected={expected}")
        query = urllib.parse.urlencode({
            "symbol": "BTCUSDT", "interval": "1m",
            "startTime": start_ms, "endTime": end_ms, "limit": 1000
        })
        last_error = None
        payload = None
        for host in API_HOSTS:
            request = urllib.request.Request(
                host + "/fapi/v1/markPriceKlines?" + query,
                headers={"User-Agent": "AlphaTradingEngine-G40/1.0"})
            for attempt in range(2):
                try:
                    with urllib.request.urlopen(request, timeout=20) as response:
                        candidate_payload = json.loads(response.read().decode("utf-8"))
                    if candidate_payload:
                        payload = candidate_payload
                        break
                    last_error = ValueError(f"{host} returned no mark-price rows")
                except Exception as exc:
                    last_error = exc
                    time.sleep(0.5 + attempt)
            if payload:
                break
        if payload is None and daily_errors:
            raise SystemExit(
                f"Unable to repair mark-price gap: daily archives failed "
                f"({daily_errors}); last API error: {last_error}")
        if payload is not None:
            print(f"mark_gap_api_payload_rows={len(payload)}")
        for row in (payload or []):
            if len(row) < 7:
                raise SystemExit("Malformed Binance markPriceKlines response")
            ts = int(row[0])
            close_time = int(row[6])
            values = list(map(float, row[1:5]))
            if close_time != ts + 59999 or not all(v > 0 for v in values):
                raise SystemExit(f"Invalid Binance repair candle at {ts}")
            by_time[ts] = [ts, close_time] + values + [0.0]

    missing = [ts for ts in expected if ts not in by_time]
    print(f"mark_price_gap_source_rows={len(by_time)} "
          f"unpublished_minutes={len(missing)}")
    return by_time, expected

rows = 0
first = last = None
gap_repairs = []
with open(OUT, "w", newline="") as out:
    out.write("ALPHA_KLINES_V1\nBTCUSDT,1m\n")
    writer = csv.writer(out)
    for archive in archives:
        with zipfile.ZipFile(archive) as z:
            names = [n for n in z.namelist() if n.endswith(".csv")]
            if len(names) != 1:
                raise SystemExit(f"Expected one CSV in {archive}")
            with z.open(names[0]) as raw:
                for row in csv.reader(line.decode("utf-8") for line in raw):
                    if not row or row[0].strip().lower().replace(" ", "_") == "open_time":
                        continue
                    if len(row) < 7:
                        raise SystemExit(f"Malformed mark-price row in {archive}: {row}")
                    ts = int(row[0])
                    values = list(map(float, row[1:5]))
                    close_time = int(row[6])
                    if close_time != ts + 59999 or not all(v > 0 for v in values):
                        raise SystemExit(f"Invalid mark-price candle at {ts}")
                    if last is not None and ts <= last:
                        continue
                    if last is not None and ts - last != 60000:
                        if ts < last:
                            raise SystemExit(f"Unordered mark-price archive at {ts}")
                        gap_rows, expected = fetch_gap(last + 60000, ts - 60000)
                        cursor = 0
                        while cursor < len(expected):
                            missing_ts = expected[cursor]
                            if missing_ts in gap_rows:
                                repaired = gap_rows[missing_ts]
                                writer.writerow([repaired[0], repaired[1]] +
                                                [format(v, ".15g") for v in repaired[2:6]] +
                                                ["0"])
                                rows += 1
                                cursor += 1
                                continue
                            run_start = cursor
                            while cursor < len(expected) and expected[cursor] not in gap_rows:
                                cursor += 1
                            for unavailable_ts in expected[run_start:cursor]:
                                # Placeholder OHLC is never used as a price:
                                # the G40 execution path receives the manifest
                                # and aborts if any position is exposed here.
                                placeholder = [unavailable_ts, unavailable_ts + 59999,
                                               1.0, 1.0, 1.0, 1.0]
                                writer.writerow(placeholder + ["0"])
                                gap_repairs.append((unavailable_ts, "unavailable_official_mark_kline"))
                                rows += 1
                    writer.writerow([ts, close_time] +
                                    [format(v, ".15g") for v in values] + ["0"])
                    first = ts if first is None else first
                    last, rows = ts, rows + 1

if rows < 1_500_000:
    raise SystemExit(f"Insufficient mark-price rows: {rows}")
print(f"mark_price_rows={rows}")
print(f"first_open_time_ms={first}")
print(f"last_open_time_ms={last}")
print(f"output={OUT}")

with open(OUT.replace(".csv", "_gaps.csv"), "w", newline="") as manifest:
    writer = csv.writer(manifest)
    writer.writerow(["timestamp_ms", "method"])
    for timestamp_ms, method in gap_repairs:
        writer.writerow([timestamp_ms, method])
print(f"unavailable_mark_price_minutes={len(gap_repairs)}")
print(f"gap_manifest={OUT.replace('.csv', '_gaps.csv')}")
