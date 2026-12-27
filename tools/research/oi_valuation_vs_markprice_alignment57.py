#!/usr/bin/env python3
"""Infer current archive OI valuation snapshot alignment from official mark-price 5m bars."""
import csv,io,json,math,zipfile
from pathlib import Path
ROOT=Path("/tmp/round57-data")
DAYS=["2026-06-24","2026-06-25","2026-11-15","2026-11-16","2026-09-28"]
def rows(path):
 with zipfile.ZipFile(path) as z:
  n=next(x for x in z.namelist() if x.endswith(".csv"))
  return list(csv.reader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig")))
def main():
 out=[]
 for d in DAYS:
  mp=ROOT/f"BTCUSDT-metrics-{d}.zip"
  kp=ROOT/f"BTCUSDT-5m-{d}.zip"
  mr=rows(mp);kr=rows(kp)
  if mr and "create_time" in mr[0]:
   mh=mr.pop(0)
  else:
   raise RuntimeError("Metrics CSV header missing or unexpected")
  if kr and ("open_time" in kr[0][0].lower() or "open time" in kr[0][0].lower()):
   kr.pop(0)
  mi={x:i for i,x in enumerate(mh)}
  # Binance kline archive schema: open time, OHLC, volume, close time, ...
  bars={int(r[0]):float(r[4]) for r in kr if len(r)>=5}
  samples=[]
  for r in mr:
   try:
    t=int(__import__("datetime").datetime.fromisoformat(r[mi["create_time"]]).replace(tzinfo=__import__("datetime").timezone.utc).timestamp()*1000)
    oi=float(r[mi["sum_open_interest"]]);val=float(r[mi["sum_open_interest_value"]])
    if oi<=0 or val<=0:continue
    implied=val/oi
    prev=bars.get(t-300000);same=bars.get(t)
    if prev and same:
     samples.append((implied,prev,same))
   except (ValueError,KeyError,IndexError):continue
  results=[]
  for label,idx in [("previous_bar_close_at_T",1),("same_label_bar_close_at_T_plus_5m",2)]:
   errs=[abs(math.log(sample[0]/sample[idx])) for sample in samples]
   results.append({"alignment":label,"n":len(errs),
    "median_abs_log_error":sorted(errs)[len(errs)//2] if errs else None,
    "mean_abs_log_error":sum(errs)/len(errs) if errs else None,
    "within_1bp":sum(e<=0.0001 for e in errs),
    "within_5bp":sum(e<=0.0005 for e in errs)})
  out.append({"date":d,"metrics_rows":len(mr),"mark_price_bars":len(bars),
   "implied_price_samples":len(samples),"alignments":results})
 print(json.dumps(out,indent=2))
if __name__=="__main__":main()
