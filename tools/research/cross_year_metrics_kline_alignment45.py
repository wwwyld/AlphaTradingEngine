#!/usr/bin/env python3
"""Cross-year audit of Binance USD-M Metrics/Kline five-minute window alignment."""
import csv, io, json, math, zipfile
from pathlib import Path
from datetime import datetime

ROOT=Path("/tmp/round45-data")
DATES=["2024-03-15","2024-09-15","2025-03-15","2025-09-15","2026-03-15","2026-09-15"]
OFFSETS=[-600000,-300000,0,300000,600000]

def parse_ts(v):
    try:
        n=int(v)
        return n if n>10**12 else n*1000
    except Exception:
        return int(datetime.fromisoformat(v.replace("Z","+00:00")).timestamp()*1000)

def rows(path):
    with zipfile.ZipFile(path) as z:
        name=next(n for n in z.namelist() if n.endswith(".csv"))
        return list(csv.reader(io.TextIOWrapper(z.open(name),encoding="utf-8-sig")))

def corr(a,b):
    n=len(a)
    if n<3:return None
    ma=sum(a)/n; mb=sum(b)/n
    va=sum((x-ma)**2 for x in a); vb=sum((y-mb)**2 for y in b)
    if not va or not vb:return None
    return sum((x-ma)*(y-mb) for x,y in zip(a,b))/math.sqrt(va*vb)

def main():
    results=[]
    for day in DATES:
        mp=ROOT/f"BTCUSDT-metrics-{day}.zip"
        kp=ROOT/f"BTCUSDT-5m-{day}.zip"
        item={"date":day,"metrics_file":mp.exists(),"kline_file":kp.exists()}
        if not mp.exists() or not kp.exists():
            item["status"]="missing_archive"
            results.append(item); continue
        mr=rows(mp); kr=rows(kp)
        mh=mr[0]
        mi=mh.index("create_time"); ri=mh.index("sum_taker_long_short_vol_ratio")
        metrics={parse_ts(r[mi]):float(r[ri]) for r in mr[1:] if r[ri] not in ("","0")}
        if kr and kr[0][0].lower() in ("open_time","open time"): kr=kr[1:]
        klines={}
        for r in kr:
            t=parse_ts(r[0]); vol=float(r[5]); buy=float(r[9]); sell=vol-buy
            if buy>0 and sell>0: klines[t]=buy/sell
        comparisons=[]
        for off in OFFSETS:
            pairs=[(math.log(mv),math.log(klines[t+off])) for t,mv in metrics.items() if t+off in klines and mv>0]
            aa=[x for x,y in pairs]; bb=[y for x,y in pairs]
            comparisons.append({"offset_ms":off,"n":len(pairs),"pearson_log_ratio":corr(aa,bb),
              "mae_log_ratio":sum(abs(x-y) for x,y in pairs)/len(pairs) if pairs else None})
        item.update({"status":"ok","metrics_rows":len(metrics),"kline_rows":len(klines),"comparisons":comparisons})
        results.append(item)
    print(json.dumps({"dates":DATES,"results":results},indent=2))
if __name__=="__main__":main()
