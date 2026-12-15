#!/usr/bin/env python3
"""Normalize Binance USD-M funding archives against mark-price 1m candles.

Funding timestamps in the archive may contain a sub-second millisecond offset
(e.g. settlement time +1ms). Match only to the containing minute's mark-price
OPEN when the offset is <= 1000ms. This is a minute-resolution proxy, not the
exchange's exact instantaneous settlement mark.
"""
import bisect, csv, glob, math, os, zipfile

ROOT = "data/historical/binance_um/BTCUSDT"
FUND = os.path.join(ROOT, "fundingRate")
MARK = os.path.join(ROOT, "markPriceKlines", "1m")
MINUTE_MS = 60_000
MAX_LAG_MS = 120_000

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
        if not math.isclose(marks[ts], op, rel_tol=0.0, abs_tol=1e-12):
            raise SystemExit(f"Conflicting duplicate mark-price timestamp {ts}")
        continue
    if op <= 0:
        raise SystemExit(f"Invalid mark price at {ts}")
    marks[ts] = op
if not marks:
    raise SystemExit("No mark-price candles found")
mark_times = sorted(marks)

events = {}
for path, row in rows_from_zips(FUND + "/*.zip"):
    head = [x.strip().lower().replace(" ", "_") for x in row]
    if any(x in head for x in ("calc_time", "funding_time", "fundingtime")):
        idx_time = next(i for i,x in enumerate(head) if x in ("calc_time","funding_time","fundingtime"))
        idx_rate = next((i for i,x in enumerate(head) if x in ("last_funding_rate","funding_rate","fundingrate")), None)
        if idx_rate is None:
            raise SystemExit(f"Funding rate column missing in {path}")
        continue
    if len(row) <= max(idx_time, idx_rate):
        raise SystemExit(f"Malformed funding row in {path}: {row}")
    ts, rate = int(float(row[idx_time])), float(row[idx_rate])
    minute_ts = (ts // MINUTE_MS) * MINUTE_MS
    # Prefer the containing minute; otherwise use only the latest earlier mark.
    pos = bisect.bisect_right(mark_times, minute_ts) - 1
    if pos < 0:
        raise SystemExit(f"No prior mark-price candle for funding timestamp {ts}")
    source_ts = mark_times[pos]
    lag = ts - source_ts
    if lag < 0 or lag > MAX_LAG_MS:
        raise SystemExit(f"Prior mark-price candle lag {lag}ms exceeds {MAX_LAG_MS}ms at {ts}")
    if ts in events:
        raise SystemExit(f"Duplicate funding timestamp {ts}")
    events[ts] = (source_ts, marks[source_ts], rate, lag)

if not events:
    raise SystemExit("No funding events normalized")
out = os.path.join(ROOT, "funding_events.csv")
with open(out, "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["timestamp_ms","mark_price_source_time_ms","mark_price_1m_open","funding_rate","mark_price_lag_ms"])
    for ts,(source_ts,mark,rate,offset) in sorted(events.items()):
        w.writerow([ts, source_ts, format(mark, ".15g"), format(rate, ".15g"), offset])
print(f"normalized_funding_events={len(events)}")
print(f"first_timestamp_ms={min(events)}")
print(f"last_timestamp_ms={max(events)}")
print("mark_price_method=latest_prior_1m_mark_open_proxy")
print(f"max_mark_price_lag_ms={max(v[3] for v in events.values())}")
