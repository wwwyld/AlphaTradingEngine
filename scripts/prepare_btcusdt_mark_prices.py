#!/usr/bin/env python3
"""Build a strict continuous 1m Binance USD-M BTCUSDT mark-price cache.

Canonical monthly archives are preferred. If an archive has an isolated missing
minute, the missing interval is repaired from Binance's public markPriceKlines
endpoint and every returned timestamp is checked. The backtest itself remains
fully offline and consumes only the generated local cache.
"""
import csv
import glob
import json
import os
import time
import urllib.parse
import urllib.request
import zipfile

ROOT = "data/historical/binance_um/BTCUSDT/markPriceKlines/1m"
OUT = "data/historical/binance_um/BTCUSDT/BTCUSDT_markPrice_1m.csv"
API = "https://fapi.binance.com/fapi/v1/markPriceKlines"
archives = sorted(glob.glob(ROOT + "/BTCUSDT-1m-*.zip"))

def archive_period(path):
    return os.path.basename(path)[len("BTCUSDT-1m-"):-len(".zip")]

monthly = {archive_period(p) for p in archives if len(archive_period(p)) == 7}
archives = [p for p in archives
            if not (len(archive_period(p)) == 10 and
                    archive_period(p)[:7] in monthly)]
if not archives:
    raise SystemExit("No BTCUSDT mark-price 1m archives found")

def fetch_gap(start_ms, end_ms):
    """Fetch and validate every minute in a bounded archive gap."""
    expected = list(range(start_ms, end_ms + 1, 60000))
    if not expected or expected[-1] != end_ms or len(expected) > 1000:
        raise SystemExit(
            f"Mark-price archive gap too large or misaligned: {start_ms}..{end_ms}")
    query = urllib.parse.urlencode({
        "symbol": "BTCUSDT", "interval": "1m",
        "startTime": start_ms, "endTime": end_ms, "limit": 1000
    })
    request = urllib.request.Request(
        API + "?" + query, headers={"User-Agent": "AlphaTradingEngine-G40/1.0"})
    last_error = None
    for attempt in range(3):
        try:
            with urllib.request.urlopen(request, timeout=20) as response:
                payload = json.loads(response.read().decode("utf-8"))
            break
        except Exception as exc:
            last_error = exc
            if attempt == 2:
                raise SystemExit(f"Unable to repair mark-price gap: {last_error}")
            time.sleep(1 + attempt)
    by_time = {}
    for row in payload:
        if len(row) < 7:
            raise SystemExit("Malformed Binance markPriceKlines response")
        ts = int(row[0])
        close_time = int(row[6])
        values = list(map(float, row[1:5]))
        if close_time != ts + 59999 or not all(v > 0 for v in values):
            raise SystemExit(f"Invalid Binance repair candle at {ts}")
        by_time[ts] = [ts, close_time] + values + [0.0]
    if sorted(by_time) != expected:
        raise SystemExit(
            f"Binance repair did not fill exact gap {start_ms}..{end_ms}: "
            f"expected {len(expected)}, received {len(by_time)}")
    print(f"repaired_mark_price_minutes={len(expected)} source=Binance_Futures_API "
          f"from={start_ms} to={end_ms}")
    return [by_time[ts] for ts in expected]

rows = 0
first = last = None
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
                    if last is not None and ts == last:
                        continue
                    if last is not None and ts - last != 60000:
                        if ts < last:
                            raise SystemExit(f"Unordered mark-price archive at {ts}")
                        gap = fetch_gap(last + 60000, ts - 60000)
                        for repaired in gap:
                            writer.writerow([repaired[0], repaired[1]] +
                                            [format(v, ".15g") for v in repaired[2:6]] +
                                            ["0"])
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
