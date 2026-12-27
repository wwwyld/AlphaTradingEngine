#!/usr/bin/env python3
"""Residual diagnostics for aligned Binance Metrics and Kline taker buy/sell ratios."""
import csv,io,json,math,zipfile
from pathlib import Path
from datetime import datetime
ROOT=Path("/tmp/round46-data")
DATES=["2024-03-15","2024-09-15","2025-03-15","2025-09-15","2026-03-15","2026-09-15"]
def ts(v):
 try:
  n=int(v); return n if n>10**12 else n*1000
 except Exception:return int(datetime.fromisoformat(v.replace("Z","+00:00")).timestamp()*1000)
def read(p):
 with zipfile.ZipFile(p) as z:
  n=next(x for x in z.namelist() if x.endswith(".csv"))
  return list(csv.reader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig")))
def quantile(a,q):
 a=sorted(a); pos=(len(a)-1)*q; lo=int(pos); hi=min(lo+1,len(a)-1); return a[lo]+(a[hi]-a[lo])*(pos-lo)
def main():
 out=[]
 for d in DATES:
  mr=read(ROOT/f"BTCUSDT-metrics-{d}.zip"); kr=read(ROOT/f"BTCUSDT-5m-{d}.zip")
  h=mr[0]; ti=h.index("create_time"); ri=h.index("sum_taker_long_short_vol_ratio")
  m={ts(r[ti]):float(r[ri]) for r in mr[1:] if r[ri] not in ("","0")}
  if kr and kr[0][0].lower() in ("open_time","open time"):kr=kr[1:]
  k={}
  for r in kr:
   t=ts(r[0]); v=float(r[5]); b=float(r[9]); s=v-b
   if b>0 and s>0:k[t]=b/s
  pairs=[(math.log(m[t]),math.log(k[t-300000])) for t in m if t-300000 in k and m[t]>0]
  x=[a for a,b in pairs]; y=[b for a,b in pairs]; residual=[a-b for a,b in pairs]; ab=[abs(z) for z in residual]
  mx=sum(x)/len(x); my=sum(y)/len(y); vx=sum((z-mx)**2 for z in x)
  slope=sum((a-mx)*(b-my) for a,b in pairs)/vx
  intercept=my-slope*mx
  out.append({"date":d,"n":len(pairs),"log_ratio_bias_mean":sum(residual)/len(residual),
   "log_ratio_bias_median":quantile(residual,.5),"abs_error_p90":quantile(ab,.9),
   "abs_error_p95":quantile(ab,.95),"abs_error_max":max(ab),
   "regression_slope_metrics_on_kline":slope,"regression_intercept":intercept,
   "mean_metrics_ratio":sum(math.exp(a) for a,b in pairs)/len(pairs),
   "mean_kline_ratio":sum(math.exp(b) for a,b in pairs)/len(pairs)})
 print(json.dumps(out,indent=2))
if __name__=="__main__":main()
