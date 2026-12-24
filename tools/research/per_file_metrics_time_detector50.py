#!/usr/bin/env python3
"""Per-file time-label detector using independent Binance aggTrades flow."""
import csv,io,json,math,zipfile
from collections import defaultdict,Counter
from itertools import chain
from pathlib import Path
from datetime import datetime
ROOT=Path("/tmp/round50-data")
DATES=["2024-03-15","2024-09-15","2025-03-15","2025-09-15",
"2026-03-15","2026-06-24","2026-06-25","2026-06-26",
"2026-09-15","2026-10-20","2026-11-15","2026-11-16","2026-11-17"]
OFFSETS=[-600000,-300000,0,300000,600000]
def ts(v):
 try:
  n=int(v);return n if n>10**12 else n*1000
 except:return int(datetime.fromisoformat(v.replace("Z","+00:00")).timestamp()*1000)
def read_metrics(p):
 with zipfile.ZipFile(p) as z:
  n=next(x for x in z.namelist() if x.endswith(".csv"))
  reader=csv.reader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig"))
  h=next(reader);ti=h.index("create_time");ri=h.index("sum_taker_long_short_vol_ratio")
  raw=[]; vals={}
  for r in reader:
   if len(r)<=max(ti,ri) or not r[ri]:continue
   t=ts(r[ti]);raw.append(t);vals[t]=float(r[ri])
 return vals,raw
def corr(x,y):
 n=len(x);mx=sum(x)/n;my=sum(y)/n
 vx=sum((a-mx)**2 for a in x);vy=sum((b-my)**2 for b in y)
 return sum((a-mx)*(b-my) for a,b in zip(x,y))/math.sqrt(vx*vy) if vx and vy else None
def main():
 out=[]
 for d in DATES:
  mp=ROOT/f"BTCUSDT-metrics-{d}.zip"; ap=ROOT/f"BTCUSDT-aggTrades-{d}.zip"
  m,raw=read_metrics(mp)
  flows=defaultdict(lambda:[0.0,0.0])
  with zipfile.ZipFile(ap) as z:
   n=next(x for x in z.namelist() if x.endswith(".csv"))
   reader=csv.reader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig"))
   first=next(reader)
   it=reader if first and first[0].lower() in ("agg_trade_id","aggtradeid") else chain([first],reader)
   for r in it:
    if len(r)<7:continue
    t=ts(r[5]);bucket=(t//300000)*300000
    qty=float(r[2]);maker=r[6].strip().lower()=="true"
    flows[bucket][1 if maker else 0]+=qty
  ratios={t:v[0]/v[1] for t,v in flows.items() if v[0]>0 and v[1]>0}
  comps=[]
  for off in OFFSETS:
   p=[(math.log(m[t]),math.log(ratios[t+off])) for t in m if t+off in ratios and m[t]>0]
   x=[a for a,b in p];y=[b for a,b in p]
   comps.append({"offset_ms":off,"n":len(p),"corr":corr(x,y),
    "mae":sum(abs(a-b) for a,b in p)/len(p) if p else None})
  diffs=Counter((b-a)//1000 for a,b in zip(sorted(raw),sorted(raw)[1:]))
  out.append({"date":d,"metrics_rows":len(raw),"unique_timestamps":len(set(raw)),
   "duplicate_timestamps":len(raw)-len(set(raw)),"offgrid_timestamps":sum(t%300000!=0 for t in raw),
   "aggtrade_buckets":len(ratios),"best_offset":min(comps,key=lambda x:x["mae"] if x["mae"] is not None else float("inf")),
   "comparisons":comps})
 print(json.dumps(out,indent=2))
if __name__=="__main__":main()
