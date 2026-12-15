#!/usr/bin/env python3
"""Find funding settlements lacking a nearby prior mark-price 1m candle."""
import bisect, csv, glob, os, zipfile
ROOT="data/historical/binance_um/BTCUSDT"
FUND=os.path.join(ROOT,"fundingRate")
MARK=os.path.join(ROOT,"markPriceKlines","1m")
MAX_LAG=120_000

def rows(pattern):
    for p in sorted(glob.glob(pattern)):
        with zipfile.ZipFile(p) as z:
            names=[n for n in z.namelist() if n.lower().endswith(".csv")]
            if len(names)!=1: raise SystemExit(f"Expected one CSV in {p}")
            with z.open(names[0]) as f:
                for row in csv.reader(line.decode("utf-8-sig") for line in f):
                    if row: yield p,row

times=set()
for p,r in rows(MARK+"/*.zip"):
    if r[0].strip().lower().replace(" ","_") in ("open_time","open_time_ms"): continue
    if len(r)<6: raise SystemExit(f"Malformed mark row in {p}")
    times.add(int(r[0]))
ordered=sorted(times)
if not ordered: raise SystemExit("No mark-price rows")
missing=set()
checked=0
for p,r in rows(FUND+"/*.zip"):
    h=[x.strip().lower().replace(" ","_") for x in r]
    if any(x in h for x in ("calc_time","funding_time","fundingtime")): 
        ti=next(i for i,x in enumerate(h) if x in ("calc_time","funding_time","fundingtime"))
        continue
    if len(r)<=ti: raise SystemExit(f"Malformed funding row in {p}")
    ts=int(float(r[ti])); minute=(ts//60_000)*60_000
    i=bisect.bisect_right(ordered,minute)-1
    lag=ts-ordered[i] if i>=0 else None
    checked+=1
    if lag is None or lag<0 or lag>MAX_LAG:
        day=(ts//86_400_000)*86_400_000
        missing.add(day)
dates=[]
for day in sorted(missing):
    import datetime
    dates.append(datetime.datetime.fromtimestamp(day/1000,datetime.timezone.utc).strftime("%Y-%m-%d"))
with open("/tmp/mark-gap-dates.txt","w") as f:
    f.write("\\n".join(dates) + ("\\n" if dates else ""))
for date in dates:
    print(date)
print(f"funding_events_checked={checked}")
print(f"days_needing_daily_mark_archive={len(missing)}")
