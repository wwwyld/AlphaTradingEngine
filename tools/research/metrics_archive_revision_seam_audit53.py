#!/usr/bin/env python3
"""Forensic recheck of current Metrics archive revisions, six-field seams and taker-flow windows."""
import csv,io,json,math,zipfile
from collections import defaultdict
from itertools import chain
from pathlib import Path
from datetime import datetime,timezone
ROOT=Path("/tmp/round53-data")
DAYS=["2026-06-23","2026-06-24","2026-06-25","2026-06-26",
      "2026-11-14","2026-11-15","2026-11-16","2026-11-17"]
FIELDS=["sum_open_interest","sum_open_interest_value","count_toptrader_long_short_ratio",
        "sum_toptrader_long_short_ratio","count_long_short_ratio","sum_taker_long_short_vol_ratio"]
def epoch(s):
 return int(datetime.fromisoformat(s).replace(tzinfo=timezone.utc).timestamp()*1000)
def load_metrics(day):
 p=ROOT/f"BTCUSDT-metrics-{day}.zip"
 with zipfile.ZipFile(p) as z:
  n=next(x for x in z.namelist() if x.endswith(".csv"))
  return list(csv.DictReader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig")))
def load_flows(day):
 f=defaultdict(lambda:[0.0,0.0])
 p=ROOT/f"BTCUSDT-aggTrades-{day}.zip"
 with zipfile.ZipFile(p) as z:
  n=next(x for x in z.namelist() if x.endswith(".csv"))
  rd=csv.reader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig"))
  first=next(rd);it=rd if first and first[0].lower() in ("agg_trade_id","aggtradeid") else chain([first],rd)
  for r in it:
   if len(r)<7:continue
   t=int(r[5]);b=t//300000*300000;q=float(r[2])
   f[b][1 if r[6].strip().lower()=="true" else 0]+=q
 return {t:v[0]/v[1] for t,v in f.items() if v[0]>0 and v[1]>0}
def corr(x,y):
 n=len(x);mx=sum(x)/n;my=sum(y)/n
 vx=sum((a-mx)**2 for a in x);vy=sum((b-my)**2 for b in y)
 return sum((a-mx)*(b-my) for a,b in zip(x,y))/math.sqrt(vx*vy) if vx and vy else None
def main():
 data={d:load_metrics(d) for d in DAYS}
 rows={}
 flows={}
 for d in DAYS:
  rows[d]={r["create_time"]:r for r in data[d]}
  flows[d]=load_flows(d)
 daily=[]
 for d in DAYS:
  m=rows[d];pairs=[]
  for off in (-300000,0,300000):
   ps=[]
   for label,r in m.items():
    t=epoch(label);bucket=t+off
    # aggTrades are split by UTC date; select flow from all downloaded day files
    v=allflows.get(bucket)
    try:a=float(r["sum_taker_long_short_vol_ratio"])
    except:continue
    if v and a>0:ps.append((a,v))
   x=[math.log(a) for a,v in ps];y=[math.log(v) for a,v in ps]
   pairs.append({"offset_ms":off,"n":len(ps),"corr":corr(x,y),
    "mae_log":sum(abs(a-b) for a,b in zip(x,y))/len(ps) if ps else None})
  daily.append({"date":d,"rows":len(m),"first":min(m),"last":max(m),
   "best_offset":min(pairs,key=lambda x:x["mae_log"] if x["mae_log"] is not None else 1e9),
   "comparisons":pairs})
 seams=[]
 for a,b in zip(DAYS,DAYS[1:]):
  if (datetime.fromisoformat(b)-datetime.fromisoformat(a)).days!=1:continue
  ra=rows[a].get(a+" 23:55:00");rb=rows[b].get(b+" 00:00:00")
  if not ra or not rb:continue
  comp={}
  for f in FIELDS:
   va=ra.get(f,"");vb=rb.get(f,"")
   try:
    fa=float(va);fb=float(vb);eq=fa==fb;rel=abs(fa-fb)/max(abs(fa),abs(fb),1e-30)
   except: eq=(va==vb);rel=None
   comp[f]={"previous_2355":va,"next_0000":vb,"exact_equal":eq,"relative_difference":rel}
  seams.append({"pair":[a,b],"previous_label":a+" 23:55:00","next_label":b+" 00:00:00",
   "equal_fields":sum(v["exact_equal"] for v in comp.values()),"field_comparison":comp})
 print(json.dumps({"daily":daily,"seams":seams},indent=2))
if __name__=="__main__":
 allflows={}
 for day in DAYS:
  allflows.update(load_flows(day))
 main()
