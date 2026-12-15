#!/usr/bin/env python3
"""Build reproducible UTC-daily BTCUSDT sentiment factors from Binance UM archives.

Input: validated BTCUSDT 1m archive ZIPs with standard 12-column Binance klines,
plus normalized funding_events.csv. Output is factor data, not a vendor Fear & Greed
series. Each row describes a UTC day and is only usable from the next UTC day.
"""
import csv, glob, math, os, sys, zipfile
from collections import defaultdict
from datetime import datetime, timezone

ROOT = "data/historical/binance_um/BTCUSDT"
ARCHIVES = os.path.join(ROOT, "1m", "BTCUSDT-1m-*.zip")
FUNDING = os.path.join(ROOT, "funding_events.csv")
OUTPUT = os.path.join(ROOT, "daily_sentiment_factors.csv")
DAY_MS = 86_400_000

daily = {}
last_ts = None
for archive in sorted(glob.glob(ARCHIVES)):
    with zipfile.ZipFile(archive) as z:
        names = [n for n in z.namelist() if n.endswith(".csv")]
        if len(names) != 1:
            raise SystemExit(f"Expected exactly one CSV in {archive}")
        with z.open(names[0]) as raw:
            for row in csv.reader(line.decode("utf-8-sig") for line in raw):
                if not row or row[0].strip().lower().replace(" ", "_") == "open_time":
                    continue
                if len(row) < 11:
                    raise SystemExit(f"Binance kline row needs >=11 columns: {archive}")
                ts = int(row[0])
                if last_ts is not None and ts - last_ts != 60_000:
                    raise SystemExit(f"1m continuity failure at {ts}, previous={last_ts}")
                last_ts = ts
                day = (ts // DAY_MS) * DAY_MS
                op, hi, lo, close, volume = map(float, row[1:6])
                taker_buy_base = float(row[9])
                if not all(math.isfinite(x) for x in (op, hi, lo, close, volume, taker_buy_base)):
                    raise SystemExit(f"Non-finite kline field at {ts}")
                if volume < 0 or taker_buy_base < 0 or taker_buy_base > volume + 1e-10:
                    raise SystemExit(f"Invalid volume/taker-buy values at {ts}")
                d = daily.get(day)
                if d is None:
                    daily[day] = [op, hi, lo, close, volume, taker_buy_base, 1]
                else:
                    d[1] = max(d[1], hi)
                    d[2] = min(d[2], lo)
                    d[3] = close
                    d[4] += volume
                    d[5] += taker_buy_base
                    d[6] += 1

if len(daily) < 181:
    raise SystemExit(f"Need at least 181 complete UTC days for 90d feature warm-up plus 90 prior percentile observations; got {len(daily)}")

funding_by_day = defaultdict(list)
if not os.path.exists(FUNDING):
    raise SystemExit(f"Missing normalized funding file: {FUNDING}")
with open(FUNDING, newline="") as f:
    for row in csv.DictReader(f):
        ts = int(row["timestamp_ms"])
        rate = float(row["funding_rate"])
        if not math.isfinite(rate):
            raise SystemExit(f"Invalid funding rate at {ts}")
        funding_by_day[(ts // DAY_MS) * DAY_MS].append(rate)

days = sorted(daily)
for i in range(1, len(days)):
    if days[i] - days[i-1] != DAY_MS:
        raise SystemExit(f"Daily candle gap: {days[i-1]} -> {days[i]}")

closes = [daily[d][3] for d in days]
returns = [None] + [closes[i] / closes[i-1] - 1.0 for i in range(1, len(days))]
# Funding archives are published monthly; exclude only the trailing candle days
# beyond the latest archived funding day. Internal missing days remain fatal.
latest_funding_day = max(funding_by_day) if funding_by_day else None
if latest_funding_day is None:
    raise SystemExit("No funding observations available")
rows = []
for i, day in enumerate(days):
    if day > latest_funding_day:
        break
    if i < 90:
        continue
    current = daily[day]
    # All feature windows end on the current, fully closed UTC day.
    ret30 = closes[i] / closes[i-30] - 1.0
    ret90 = closes[i] / closes[i-90] - 1.0
    high30 = max(daily[days[j]][1] for j in range(i-29, i+1))
    drawdown30 = max(0.0, 1.0 - closes[i] / high30)
    # Downside deviation: RMS of negative daily returns, with non-down days as zero.
    downside_vol = math.sqrt(sum(min(0.0, returns[j] or 0.0) ** 2
                                 for j in range(i-29, i+1)) / 30.0)
    taker_ratio = current[5] / current[4] if current[4] > 0 else 0.5
    rates = funding_by_day.get(day, [])
    if not rates:
        raise SystemExit(f"Missing funding observations for UTC day {day}; refusing to impute")
    funding_avg = sum(rates) / len(rates)
    observed_at = day + DAY_MS - 1
    rows.append([observed_at, format(ret30, ".12g"), format(ret90, ".12g"),
                 format(drawdown30, ".12g"), format(downside_vol, ".12g"),
                 format(taker_ratio, ".12g"), format(funding_avg, ".12g"),
                 len(rates)])

if not rows:
    raise SystemExit("No daily sentiment factor rows with funding observations")
with open(OUTPUT, "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["observed_at_ms","momentum_30d","momentum_90d","drawdown_30d",
                "downside_vol_30d","taker_buy_ratio","funding_rate_mean","funding_events"])
    w.writerows(rows)
print(f"daily_factor_rows={len(rows)}")
print(f"first_observed_at_ms={rows[0][0]}")
print(f"last_observed_at_ms={rows[-1][0]}")
print(f"output={OUTPUT}")
print("availability_rule=use_only_from_next_UTC_day")
print("funding_missing_days=excluded_not_imputed")
