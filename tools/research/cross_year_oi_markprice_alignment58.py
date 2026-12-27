#!/usr/bin/env python3
"""Cross-year OI implied valuation timestamp check against mark-price 5m bars."""
import csv,io,json,math,zipfile
from pathlib import Path
from datetime import datetime,timezone
ROOT=Path("/tmp/round58-data")
DAYS=["2023-03-15","2023-09-15","2024-03-15","2024-09-15",
      "2025-03-15","2025-09-15","2026-03-15","2026-06-24",
      "2026-06-25","2026-09-28","2026-11-15","2026-11-16"]
def read(p):
 with zipfile.ZipFile(p) as z:
  n=next(x for x in z.namelist() if x.endswith(".csv"))
  return list(csv.reader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig")))
def main():
 out=[]
 for d in DAYS:
  m=read(ROOT/f"BTCUSDT-metrics-{d}.zip")
  k=read(ROOT/f"BTCUSDT-5m-{d}.zip")
  if not m or "create_time" not in m[0]:raise RuntimeError("Metrics header missing "+d)
  h=m.pop(0);idx={x:i for i,x in enumerate(h)}
  if k and ("open_time" in k[0][0].lower() or "open time" in k[0][0].lower()):k.pop(0)
  bars={int(r[0]):float(r[4]) for r in k if len(r)>=5}
  errs_prev=[];errs_next=[]
  for r in m:
   try:
    t=int(datetime.fromisoformat(r[idx["create_time"]]).replace(tzinfo=timezone.utc).timestamp()*1000)
    q=float(r[idx["sum_open_interest"]]);v=float(r[idx["sum_open_interest_value"]])
    if q<=0 or v<=0:continue
    p=v/q;prev=bars.get(t-300000);nxt=bars.get(t)
    if prev is not None and nxt is not None:
     errs_prev.append(abs(math.log(p/prev)));errs_next.append(abs(math.log(p/nxt)))
   except (ValueError,KeyError,IndexError):continue
  def stats(a):
   b=sorted(a)
   return {"n":len(a),"median_abs_log_error":b[len(b)//2] if b else None,
    "mean_abs_log_error":sum(a)/len(a) if a else None,
    "within_1bp":sum(x<=0.0001 for x in a),"within_5bp":sum(x<=0.0005 for x in a)}
  out.append({"date":d,"metrics_rows":len(m),"mark_price_bars":len(bars),
   "oi_vs_close_at_T":stats(errs_prev),"oi_vs_close_at_T_plus_5m":stats(errs_next)})
 print(json.dumps(out,indent=2))
if __name__=="__main__":main()
