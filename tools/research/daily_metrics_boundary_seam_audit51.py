#!/usr/bin/env python3
"""Inspect daily archive seams and test which 5m bucket the boundary Metrics rows represent."""
import csv,io,json,zipfile
from collections import defaultdict
from itertools import chain
from pathlib import Path
from datetime import datetime,timezone
ROOT=Path("/tmp/round51-data")
PAIRS=[("2026-06-24","2026-06-25"),("2026-06-25","2026-06-26"),
       ("2026-11-15","2026-11-16"),("2026-11-16","2026-11-17")]
def ms(s):
 return int(datetime.fromisoformat(s).replace(tzinfo=timezone.utc).timestamp()*1000)
def metric_rows(day):
 with zipfile.ZipFile(ROOT/f"BTCUSDT-metrics-{day}.zip") as z:
  n=next(x for x in z.namelist() if x.endswith(".csv"))
  return list(csv.DictReader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig")))
def agg_ratio(days):
 flow=defaultdict(lambda:[0.0,0.0])
 for day in days:
  with zipfile.ZipFile(ROOT/f"BTCUSDT-aggTrades-{day}.zip") as z:
   n=next(x for x in z.namelist() if x.endswith(".csv"))
   rd=csv.reader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig"))
   first=next(rd);it=rd if first and first[0].lower() in ("agg_trade_id","aggtradeid") else chain([first],rd)
   for r in it:
    if len(r)<7:continue
    t=int(r[5]);bucket=(t//300000)*300000;q=float(r[2]);maker=r[6].lower()=="true"
    flow[bucket][1 if maker else 0]+=q
 return {t:v[0]/v[1] for t,v in flow.items() if v[0]>0 and v[1]>0}
def main():
 out=[]
 for a,b in PAIRS:
  A=metric_rows(a);B=metric_rows(b); ar={r["create_time"]:r for r in A};br={r["create_time"]:r for r in B}
  overlap=sorted(set(ar)&set(br));flow=agg_ratio([a,b])
  last=ar[a+" 23:55:00"];first=br[b+" 00:00:00"]
  def check(row,label):
   t=ms(label);v=float(row["sum_taker_long_short_vol_ratio"])
   prev=flow.get(t-300000);same=flow.get(t)
   return {"label":label,"metrics_ratio":v,"agg_ratio_prev_bucket":prev,
    "abs_log_error_prev":abs(__import__("math").log(v/prev)) if prev else None,
    "agg_ratio_same_label_bucket":same,
    "abs_log_error_same":abs(__import__("math").log(v/same)) if same else None}
  out.append({"pair":[a,b],"rows_each":[len(A),len(B)],
   "label_ranges":[[min(ar),max(ar)],[min(br),max(br)]],
   "overlap_labels":overlap,
   "previous_day_last_row":check(last,a+" 23:55:00"),
   "next_day_first_row":check(first,b+" 00:00:00")})
 print(json.dumps(out,indent=2))
if __name__=="__main__":main()
