#!/usr/bin/env python3
"""Repair missing funding-settlement mark minutes from Binance official daily archives."""
import bisect, csv, glob, hashlib, os, urllib.request, zipfile
from datetime import datetime, timezone

ROOT="data/historical/binance_um/BTCUSDT"
FUND=os.path.join(ROOT,"fundingRate")
MARK=os.path.join(ROOT,"markPriceKlines","1m")
MAX_LAG_MS=120_000

def archive_rows(pattern):
    for path in sorted(glob.glob(pattern)):
        with zipfile.ZipFile(path) as z:
            names=[n for n in z.namelist() if n.lower().endswith(".csv")]
            if len(names)!=1: raise RuntimeError(f"Expected one CSV in {path}")
            with z.open(names[0]) as f:
                for row in csv.reader(line.decode("utf-8-sig") for line in f):
                    if row: yield path,row

def funding_times():
    result=[]
    for path,row in archive_rows(FUND+"/*.zip"):
        h=[x.strip().lower().replace(" ","_") for x in row]
        if any(x in h for x in ("calc_time","funding_time","fundingtime")):
            idx=next(i for i,x in enumerate(h) if x in ("calc_time","funding_time","fundingtime"))
            continue
        if len(row)<=idx: raise RuntimeError(f"Malformed funding row in {path}")
        result.append(int(float(row[idx])))
    return result

def mark_times():
    result=set()
    for path,row in archive_rows(MARK+"/*.zip"):
        if row[0].strip().lower().replace(" ","_") in ("open_time","open_time_ms"): continue
        if len(row)<6: raise RuntimeError(f"Malformed mark row in {path}")
        result.add(int(row[0]))
    return result

marks=mark_times()
events=funding_times()
if not marks or not events: raise SystemExit("Missing mark or funding archive rows")
ordered=sorted(marks)
missing_days=set()
for ts in events:
    minute=(ts//60_000)*60_000
    i=bisect.bisect_right(ordered,minute)-1
    if i<0 or ts-ordered[i]>MAX_LAG_MS:
        missing_days.add((ts//86_400_000)*86_400_000)

for day in sorted(missing_days):
    date=datetime.fromtimestamp(day/1000,timezone.utc).strftime("%Y-%m-%d")
    name=f"BTCUSDT-1m-{date}"
    base=f"https://data.binance.vision/data/futures/um/daily/markPriceKlines/BTCUSDT/1m/{name}.zip"
    zip_path=os.path.join(MARK,name+".zip")
    checksum_path=zip_path+".CHECKSUM"
    print(f"Fetching official daily mark-price archive {name}")
    for url,path in ((base,zip_path),(base+".CHECKSUM",checksum_path)):
        req=urllib.request.Request(url,headers={"User-Agent":"AlphaTradingEngine-history-validator"})
        with urllib.request.urlopen(req,timeout=90) as response, open(path,"wb") as out:
            out.write(response.read())
    checksum=open(checksum_path,encoding="utf-8").read().split()[0].lower()
    digest=hashlib.sha256(open(zip_path,"rb").read()).hexdigest()
    if digest!=checksum: raise RuntimeError(f"SHA256 mismatch for {name}")
    with zipfile.ZipFile(zip_path) as z:
        bad=z.testzip()
        if bad: raise RuntimeError(f"Corrupt member {bad} in {name}")
    print(f"verified_daily_archive={name}")

print(f"funding_events_checked={len(events)}")
print(f"daily_mark_archives_added={len(missing_days)}")
