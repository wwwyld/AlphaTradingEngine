#!/usr/bin/env python3
"""Cross-check all six UM Metrics fields against the official REST history endpoints."""
import csv,io,json,math,urllib.parse,urllib.request,zipfile
from datetime import datetime,timezone,timedelta
from pathlib import Path
ROOT=Path("/tmp/round52-data")
DAY="2026-12-20"
BASE="https://fapi.binance.com/futures/data/"
ENDPOINTS={
 "sum_open_interest":("openInterestHist","sumOpenInterest"),
 "sum_open_interest_value":("openInterestHist","sumOpenInterestValue"),
 "count_toptrader_long_short_ratio":("topLongShortAccountRatio","longShortRatio"),
 "sum_toptrader_long_short_ratio":("topLongShortPositionRatio","longShortRatio"),
 "count_long_short_ratio":("globalLongShortAccountRatio","longShortRatio"),
 "sum_taker_long_short_vol_ratio":("takerlongshortRatio","buySellRatio")}
def ms(dt):return int(dt.timestamp()*1000)
def get_json(url):
 req=urllib.request.Request(url,headers={"User-Agent":"AlphaTradingEngine-research/1.0"})
 with urllib.request.urlopen(req,timeout=30) as r:return json.loads(r.read().decode())
def main():
 start=datetime.fromisoformat(DAY).replace(tzinfo=timezone.utc);end=start+timedelta(days=1)
 p=ROOT/f"BTCUSDT-metrics-{DAY}.zip"
 with zipfile.ZipFile(p) as z:
  n=next(x for x in z.namelist() if x.endswith(".csv"))
  rows=list(csv.DictReader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig")))
 metrics={ms(datetime.fromisoformat(r["create_time"]).replace(tzinfo=timezone.utc)):r for r in rows}
 out=[]
 for field,(endpoint,value_key) in ENDPOINTS.items():
  q=urllib.parse.urlencode({"symbol":"BTCUSDT","period":"5m","startTime":ms(start),"endTime":ms(end),"limit":500})
  url=BASE+endpoint+"?"+q
  data=get_json(url)
  api={int(r["timestamp"]):float(r[value_key]) for r in data if value_key in r}
  comparisons=[]
  for off in (-300000,0,300000):
   pairs=[(float(m[field]),api[t+off]) for t,m in metrics.items() if t+off in api]
   if not pairs:
    comparisons.append({"offset_ms":off,"n":0,"mae_relative":None,"corr":None});continue
   x=[a for a,b in pairs];y=[b for a,b in pairs]
   mx=sum(x)/len(x);my=sum(y)/len(y)
   vx=sum((a-mx)**2 for a in x);vy=sum((b-my)**2 for b in y)
   c=sum((a-mx)*(b-my) for a,b in pairs)/math.sqrt(vx*vy) if vx and vy else None
   comparisons.append({"offset_ms":off,"n":len(pairs),"corr":c,
    "mae_relative":sum(abs(a-b)/max(abs(b),1e-12) for a,b in pairs)/len(pairs),
    "mean_abs":sum(abs(a-b) for a,b in pairs)/len(pairs)})
  best=min(comparisons,key=lambda x:x["mae_relative"] if x["mae_relative"] is not None else float("inf"))
  out.append({"metrics_field":field,"endpoint":endpoint,"api_rows":len(api),
    "metrics_rows":len(metrics),"best_offset":best,"comparisons":comparisons})
 print(json.dumps({"day":DAY,"results":out},indent=2))
if __name__=="__main__":main()
