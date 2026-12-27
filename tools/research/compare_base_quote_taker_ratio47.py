#!/usr/bin/env python3
"""Compare Binance Metrics taker ratio with aligned Kline base and quote volume ratios."""
import csv,io,json,math,zipfile
from pathlib import Path
from datetime import datetime
ROOT=Path("/tmp/round47-data")
DATES=["2024-03-15","2024-09-15","2025-03-15","2025-09-15","2026-03-15","2026-09-15"]
def ts(v):
 try:
  n=int(v);return n if n>10**12 else n*1000
 except Exception:return int(datetime.fromisoformat(v.replace("Z","+00:00")).timestamp()*1000)
def read(p):
 with zipfile.ZipFile(p) as z:
  n=next(x for x in z.namelist() if x.endswith(".csv"))
  return list(csv.reader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig")))
def corr(x,y):
 n=len(x);mx=sum(x)/n;my=sum(y)/n
 vx=sum((a-mx)**2 for a in x);vy=sum((b-my)**2 for b in y)
 return sum((a-mx)*(b-my) for a,b in zip(x,y))/math.sqrt(vx*vy) if vx and vy else None
def stats(metrics,ratios):
 pairs=[(math.log(metrics[t]),math.log(ratios[t-300000])) for t in metrics if t-300000 in ratios and metrics[t]>0]
 x=[a for a,b in pairs];y=[b for a,b in pairs];d=[a-b for a,b in pairs]
 return {"n":len(pairs),"corr":corr(x,y),"mean_log_bias":sum(d)/len(d),
 "mae_log":sum(abs(z) for z in d)/len(d),"p95_abs_log":sorted(abs(z) for z in d)[int(.95*(len(d)-1))]}
def main():
 out=[]
 for day in DATES:
  mr=read(ROOT/f"BTCUSDT-metrics-{day}.zip");kr=read(ROOT/f"BTCUSDT-5m-{day}.zip")
  h=mr[0];ti=h.index("create_time");ri=h.index("sum_taker_long_short_vol_ratio")
  metrics={ts(r[ti]):float(r[ri]) for r in mr[1:] if r[ri] not in ("","0")}
  if kr and kr[0][0].lower() in ("open_time","open time"):kr=kr[1:]
  base={};quote={}
  for r in kr:
   t=ts(r[0]);bv=float(r[5]);bb=float(r[9]);qv=float(r[7]);qb=float(r[10])
   if bb>0 and bv-bb>0:base[t]=bb/(bv-bb)
   if qb>0 and qv-qb>0:quote[t]=qb/(qv-qb)
  out.append({"date":day,"base_volume":stats(metrics,base),"quote_volume":stats(metrics,quote)})
 print(json.dumps(out,indent=2))
if __name__=="__main__":main()
