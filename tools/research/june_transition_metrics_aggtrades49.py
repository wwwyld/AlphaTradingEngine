#!/usr/bin/env python3
"""Resolve disputed Nov-2026 Metrics time convention using independent aggTrades."""
import csv,io,json,math,zipfile
from collections import defaultdict
from pathlib import Path
from datetime import datetime
ROOT=Path("/tmp/round49-data")
DATES=["2026-06-24","2026-06-25","2026-06-26"]
def ts(v):
 try:
  n=int(v);return n if n>10**12 else n*1000
 except:return int(datetime.fromisoformat(v.replace("Z","+00:00")).timestamp()*1000)
def zipped_rows(p):
 with zipfile.ZipFile(p) as z:
  n=next(x for x in z.namelist() if x.endswith(".csv"))
  return csv.reader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig"))
def corr(x,y):
 n=len(x);mx=sum(x)/n;my=sum(y)/n
 vx=sum((a-mx)**2 for a in x);vy=sum((b-my)**2 for b in y)
 return sum((a-mx)*(b-my) for a,b in zip(x,y))/math.sqrt(vx*vy) if vx and vy else None
def compare(m,flow,off):
 p=[(math.log(m[t]),math.log(flow[t+off])) for t in m if t+off in flow and m[t]>0 and flow[t+off]>0]
 x=[a for a,b in p];y=[b for a,b in p]
 return {"offset_ms":off,"n":len(p),"corr":corr(x,y),
         "mae":sum(abs(a-b) for a,b in p)/len(p) if p else None,
         "mean_log_bias":sum(a-b for a,b in p)/len(p) if p else None}
def main():
 results=[]
 for day in DATES:
  mr=list(zipped_rows(ROOT/f"BTCUSDT-metrics-{day}.zip"))
  mh=mr[0];ti=mh.index("create_time");ri=mh.index("sum_taker_long_short_vol_ratio")
  m={ts(r[ti]):float(r[ri]) for r in mr[1:] if r[ri] not in ("","0")}
  flows=defaultdict(lambda:[0.0,0.0])
  # aggTrades: id, price, qty, first_id, last_id, transact_time, is_buyer_maker
  with zipfile.ZipFile(ROOT/f"BTCUSDT-aggTrades-{day}.zip") as z:
   n=next(x for x in z.namelist() if x.endswith(".csv"))
   reader=csv.reader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig"))
   first=next(reader)
   if first and first[0].lower() in ("agg_trade_id","aggtradeid"): pass
   else:
    # headerless file
    reader=iter([first]+list(reader))
   for r in reader:
    if len(r)<7:continue
    t=ts(r[5]); bucket=(t//300000)*300000
    qty=float(r[2]); is_buyer_maker=r[6].strip().lower()=="true"
    # buyer is maker => taker sell; otherwise taker buy
    flows[bucket][1 if is_buyer_maker else 0]+=qty
  ratios={t:v[0]/v[1] for t,v in flows.items() if v[0]>0 and v[1]>0}
  # offsets compare metrics label T to aggTrades bucket T+offset
  results.append({"date":day,"metrics_rows":len(m),"aggtrade_buckets":len(ratios),
    "comparisons":[compare(m,ratios,o) for o in (-600000,-300000,0,300000,600000)]})
 print(json.dumps(results,indent=2))
if __name__=="__main__":main()
