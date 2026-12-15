#!/usr/bin/env python3
"""Normalize Binance USD-M funding archives against mark-price 1m candles.

Funding settlement mark is taken from the mark-price candle OPEN whose open_time
exactly equals the funding timestamp. This is an explicit 1-minute archive proxy,
not a claim to reproduce Binance's internal instantaneous settlement mark.
"""
import csv, glob, os, zipfile

ROOT = "data/historical/binance_um/BTCUSDT"
FUND = os.path.join(ROOT, "fundingRate")
MARK = os.path.join(ROOT, "markPriceKlines", "1m")

def rows_from_zips(pattern):
    for path in sorted(glob.glob(pattern)):
        with zipfile.ZipFile(path) as z:
            names = [n for n in z.namelist() if n.lower().endswith(".csv")]
            if len(names) != 1:
                raise SystemExit(f"Expected one CSV in {path}, got {names}")
            with z.open(names[0]) as f:
                for row in csv.reader(line.decode("utf-8-sig") for line in f):
                    if row:
                        yield path, row

marks = {}
for path, row in rows_from_zips(MARK + "/*.zip"):
    head = [x.strip().lower().replace(" ", "_") for x in row]
    if head[0] in ("open_time", "open time"):
        continue
    if len(row) < 6:
        raise SystemExit(f"Malformed mark-price row in {path}: {row}")
    ts, op = int(row[0]), float(row[1])
    if ts in marks:
        raise SystemExit(f"Duplicate mark-price timestamp {ts}")
    marks[ts] = op
if not marks:
    raise SystemExit("No mark-price candles found")

events = {}
for path, row in rows_from_zips(FUND + "/*.zip"):
    head = [x.strip().lower().replace(" ", "_") for x in row]
    if any(x in head for x in ("calc_time", "funding_time", "fundingtime")):
        idx_time = next(i for i,x in enumerate(head) if x in ("calc_time","funding_time","fundingtime"))
        idx_rate = next((i for i,x in enumerate(head) if x in ("last_funding_rate","funding_rate","fundingrate")), None)
        if idx_rate is None: raise SystemExit(f"Funding rate column missing in {path}")
        continue
    if len(row) < 3:
        raise SystemExit(f"Malformed funding row in {path}: {row}")
    ts, rate = int(float(row[idx_time])), float(row[idx_rate])
    if ts not in marks:
        raise SystemExit(f"No exact 1m mark-price candle at funding timestamp {ts}")
    if ts in events:
        raise SystemExit(f"Duplicate funding timestamp {ts}")
    events[ts] = (marks[ts], rate)

if not events:
    raise SystemExit("No funding events normalized")
out = os.path.join(ROOT, "funding_events.csv")
with open(out, "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["timestamp_ms","mark_price_1m_open","funding_rate"])
    for ts,(mark,rate) in sorted(events.items()):
        w.writerow([ts, format(mark, ".15g"), format(rate, ".15g")])
print(f"normalized_funding_events={len(events)}")
print(f"first_timestamp_ms={min(events)}")
print(f"last_timestamp_ms={max(events)}")
print(f"mark_price_match=exact_timestamp_1m_open_proxy")
