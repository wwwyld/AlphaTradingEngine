#!/usr/bin/env python3
"""Build a strict continuous 1m Binance USD-M BTCUSDT mark-price cache."""
import csv, glob, os, zipfile

ROOT = "data/historical/binance_um/BTCUSDT/markPriceKlines/1m"
OUT = "data/historical/binance_um/BTCUSDT/BTCUSDT_markPrice_1m.csv"
archives = sorted(glob.glob(ROOT + "/BTCUSDT-1m-*.zip"))
# Prefer canonical monthly archives. Some repository snapshots also contain a
# separately packaged daily file for a day already covered by that month.
def archive_period(path):
    return os.path.basename(path)[len("BTCUSDT-1m-"):-len(".zip")]
monthly = {archive_period(p) for p in archives if len(archive_period(p)) == 7}
archives = [p for p in archives
            if not (len(archive_period(p)) == 10 and
                    archive_period(p)[:7] in monthly)]
if not archives:
    raise SystemExit("No BTCUSDT mark-price 1m archives found")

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
                        # Binance archive can contain a separately packaged
                        # daily file overlapping its monthly archive.
                        continue
                    if last is not None and ts - last != 60000:
                        raise SystemExit(f"Mark-price continuity failure: {last} -> {ts}")
                    writer.writerow([ts, close_time] + [format(v, ".15g") for v in values] + ["0"])
                    first = ts if first is None else first
                    last, rows = ts, rows + 1

if rows < 1_500_000:
    raise SystemExit(f"Insufficient mark-price rows: {rows}")
print(f"mark_price_rows={rows}")
print(f"first_open_time_ms={first}")
print(f"last_open_time_ms={last}")
print(f"output={OUT}")
