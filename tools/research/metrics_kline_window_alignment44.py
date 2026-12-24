#!/usr/bin/env python3
"""Compare Binance 5m Metrics taker ratio with Kline-derived buy/sell ratio."""
import csv, glob, io, json, math, zipfile
from datetime import datetime, timezone
from pathlib import Path

def ts(v):
    try:
        n=int(v)
        return n if n>10**12 else n*1000
    except Exception:
        return int(datetime.fromisoformat(v.replace("Z","+00:00")).timestamp()*1000)

def read_csv_zip(path):
    with zipfile.ZipFile(path) as z:
        name=next(n for n in z.namelist() if n.endswith(".csv"))
        rows=list(csv.reader(io.TextIOWrapper(z.open(name),encoding="utf-8-sig")))
    return rows

def corr(a,b):
    n=len(a)
    if n<3:return None
    ma=sum(a)/n; mb=sum(b)/n
    va=sum((x-ma)**2 for x in a); vb=sum((y-mb)**2 for y in b)
    if va==0 or vb==0:return None
    return sum((x-ma)*(y-mb) for x,y in zip(a,b))/math.sqrt(va*vb)

def main():
    root=Path("/tmp/round44-data")
    outputs=[]
    for mp in sorted(root.glob("BTCUSDT-metrics-*.zip")):
        day="-".join(mp.stem.split("-")[-3:])
        kp=root/f"BTCUSDT-5m-{day}.zip"
        if not kp.exists():continue
        mr=read_csv_zip(mp); kr=read_csv_zip(kp)
        mh=mr[0]; mi=mh.index("create_time"); ri=mh.index("sum_taker_long_short_vol_ratio")
        metrics={ts(r[mi]):float(r[ri]) for r in mr[1:] if r[ri] not in ("","0")}
        krows=kr[1:] if kr and kr[0][0].lower() in ("open_time","open time") else kr
        klines={}
        for r in krows:
            t=ts(r[0]); vol=float(r[5]); buy=float(r[9]); sell=vol-buy
            if buy>0 and sell>0:klines[t]=buy/sell
        candidates=[]
        for offset in (-600000,-300000,0,300000,600000):
            pairs=[(math.log(mv),math.log(klines[mt+offset])) for mt,mv in metrics.items() if mt+offset in klines and mv>0]
            aa=[x for x,y in pairs]; bb=[y for x,y in pairs]
            candidates.append({"metrics_to_kline_offset_ms":offset,"n":len(pairs),"pearson_log_ratio":corr(aa,bb),"mean_abs_log_error":sum(abs(x-y) for x,y in pairs)/len(pairs) if pairs else None})
        outputs.append({"date":day,"metrics_rows":len(metrics),"kline_rows":len(klines),"offset_comparison":candidates})
    print(json.dumps(outputs,indent=2))
if __name__=="__main__":main()
