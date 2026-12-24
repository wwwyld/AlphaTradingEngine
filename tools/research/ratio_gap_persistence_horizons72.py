#!/usr/bin/env python3
"""Round 72: post-confirmation persistence of ratio-gap movement across non-overlapping horizons."""
import csv,io,json,math,hashlib,urllib.request,zipfile,random
from datetime import datetime,timezone
from pathlib import Path
from statistics import median
ROOT=Path("/tmp/round72"); ROOT.mkdir(parents=True,exist_ok=True)
DAYS=["2024-01-15","2024-01-20","2024-02-07","2024-02-15","2024-03-14","2024-03-15","2024-04-15","2024-04-21","2024-05-15","2024-05-16","2024-06-15","2024-06-23","2024-07-06","2024-07-15","2024-08-15","2024-08-21","2024-09-12","2024-09-15","2024-10-15","2024-10-23","2024-11-15","2024-11-18","2024-12-01","2024-12-15","2025-01-15","2025-01-28","2025-02-15","2025-02-27","2025-03-15","2025-03-26","2025-04-15","2025-04-25","2025-05-15","2025-05-20","2025-06-07","2025-06-15","2025-07-14","2025-07-15","2025-08-15","2025-08-17","2025-09-15","2025-09-28","2025-10-03","2025-10-15","2025-11-10","2025-11-15","2025-12-15","2025-12-21","2026-01-15","2026-01-28","2026-02-15","2026-02-27","2026-03-14","2026-03-15","2026-04-15","2026-04-17","2026-05-08","2026-05-15","2026-06-15","2026-06-23","2026-07-10","2026-07-15","2026-08-05","2026-08-15","2026-09-15","2026-09-16","2026-10-03","2026-10-15","2026-11-14","2026-11-15","2026-12-15","2026-12-17"]
BASE="https://data.binance.vision/data/futures/um/daily"
FIELDS=["count_long_short_ratio","count_toptrader_long_short_ratio","sum_toptrader_long_short_ratio"]
HORIZONS={"5-30m":(3,8),"30-60m":(8,14),"60-120m":(14,26)}
def get(url):
 req=urllib.request.Request(url,headers={"User-Agent":"AlphaTradingEngine-research/round72"})
 with urllib.request.urlopen(req,timeout=30) as r:return r.read()
def checked(url,path):
 b=get(url); h=get(url+".CHECKSUM").decode().strip().split()[0]; a=hashlib.sha256(b).hexdigest()
 if a.lower()!=h.lower():raise RuntimeError("publisher checksum mismatch "+url)
 Path(path).write_bytes(b)
 return {"url":url,"bytes":len(b),"sha256":a,"verified":True}
def ts(s):
 try:
  if str(s).isdigit():return int(s)
  d=datetime.fromisoformat(str(s).replace("Z","+00:00"))
  if d.tzinfo is None:d=d.replace(tzinfo=timezone.utc)
  return int(d.timestamp()*1000)
 except:return None
def load_csv_zip(p):
 with zipfile.ZipFile(p) as z:
  n=[x for x in z.namelist() if x.endswith(".csv")][0]
  return list(csv.DictReader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig")))
def path_variation(gaps,a,b):
 return sum(abs(gaps[x]-gaps[x-1]) for x in range(a+1,b+1))
def boot_median(values,rng,n=20000):
 if not values:return None
 out=[]
 for _ in range(n):
  s=sorted(values[rng.randrange(len(values))] for _ in values)
  m=len(s)//2
  out.append(s[m] if len(s)%2 else (s[m-1]+s[m])/2)
 out.sort()
 return [out[int(.025*n)],out[min(n-1,int(.975*n))]]
def main():
 out={"round":72,"method":"Round 70 joint pre-event volatility/absolute-return matching; 27-bar non-overlapping event/control windows; post-confirmation horizon decomposition","days":{},"horizons":{},"limitations":[
  "Metrics fields remain candidate mappings; historical REST row-level reconciliation and earliest public availability are incomplete.",
  "Metrics observation time and earliest public availability are not certified; timestamp offsets are not resolved by this study.",
  "G is relative account/position ratio composition, not absolute exposure or participant identity.",
  "The sample comprises 72 selected dates, not a continuous three-year census.",
  "Controls are required to remain in the pre-event price state throughout the follow-up horizon; this is a selected stable-control comparison, not a causal design.",
  "No causal, psychological, predictive, or trading-edge claim is made."
 ]}
 for day in DAYS:
  mn=f"BTCUSDT-metrics-{day}.zip"; kn=f"BTCUSDT-5m-{day}.zip"
  mp=ROOT/mn; kp=ROOT/kn
  prov={"metrics":checked(f"{BASE}/metrics/BTCUSDT/{mn}",mp),"klines":checked(f"{BASE}/klines/BTCUSDT/5m/{kn}",kp)}
  mr=load_csv_zip(mp)
  with zipfile.ZipFile(kp) as z:
   n=[x for x in z.namelist() if x.endswith(".csv")][0]
   kr=list(csv.reader(io.TextIOWrapper(z.open(n),encoding="utf-8-sig")))
  m={}
  for r in mr:
   t=ts(r.get("create_time"))
   try:
    vals=[float(r[f]) for f in FIELDS]
    if t is None or not all(math.isfinite(v) and v>0 for v in vals):continue
    m[t]=math.log(vals[2])-0.5*(math.log(vals[0])+math.log(vals[1]))
   except:continue
  k=[]
  for r in kr:
   try:
    t=int(r[0]); c=float(r[4])
    if c>0:k.append((t,c))
   except:continue
  k.sort(); closes=[x[1] for x in k]; price={}
  for i,(t,c) in enumerate(k):
   if i<12:continue
   ret=c/closes[i-12]-1
   lr=[math.log(closes[j]/closes[j-1]) for j in range(i-11,i+1) if closes[j-1]>0]
   rv=math.sqrt(sum(v*v for v in lr))
   state="up" if ret>0.005 else ("down" if ret< -0.005 else "range")
   price[t]=(state,ret,rv)
  offsets={}
  for off in [-300000,0,300000]:
   arr=[]
   for t,g in sorted(m.items()):
    p=price.get(t+off)
    if p:arr.append({"t":t,"gap":g,"state":p[0],"ret":p[1],"rv":p[2]})
   gaps=[x["gap"] for x in arr]
   # Confirmation occurs at i+2 (three consecutive bars in the new state).
   # Require event follow-up through i+26 and 27 bars between event anchors.
   events=[]
   for i in range(6,len(arr)-26):
    s=arr[i]["state"]; old=arr[i-1]["state"]
    if s==old or arr[i+1]["state"]!=s or arr[i+2]["state"]!=s:continue
    if arr[i-2]["state"]!=old or arr[i-3]["state"]!=old:continue
    if events and i-events[-1]["i"]<27:continue
    events.append({"i":i,"from":old,"to":s,"rv":arr[i]["rv"],"absret":abs(arr[i]["ret"]),
      "pre_delta":gaps[i-1]-gaps[i-6]})
   rv_mean=sum(x["rv"] for x in arr)/len(arr)
   ar_mean=sum(abs(x["ret"]) for x in arr)/len(arr)
   rv_sd=math.sqrt(sum((x["rv"]-rv_mean)**2 for x in arr)/len(arr)) or 1.0
   ar_sd=math.sqrt(sum((abs(x["ret"])-ar_mean)**2 for x in arr)/len(arr)) or 1.0
   candidates=[]
   for ei,e in enumerate(events):
    for j in range(6,len(arr)-26):
     if arr[j-1]["state"]!=e["from"]:continue
     if any(arr[q]["state"]!=e["from"] for q in range(j-6,j+27)):continue
     if any(abs(j-v["i"])<27 for v in events):continue
     dist=math.sqrt(((arr[j]["rv"]-e["rv"])/rv_sd)**2+((abs(arr[j]["ret"])-e["absret"])/ar_sd)**2)
     candidates.append((dist,ei,j))
   controls=[]; used_events=set(); used_centers=[]
   for dist,ei,j in sorted(candidates):
    if ei in used_events or any(abs(j-v)<27 for v in used_centers):continue
    used_events.add(ei); used_centers.append(j); e=events[ei]
    rec={"event_i":e["i"],"control_i":j,"type":e["from"]+"->"+e["to"],"distance":dist}
    for name,(a,b) in HORIZONS.items():
     rec[name+"_event_net"]=abs(gaps[e["i"]+2+b]-gaps[e["i"]+2+a])
     rec[name+"_control_net"]=abs(gaps[j+2+b]-gaps[j+2+a])
     rec[name+"_event_path"]=path_variation(gaps,e["i"]+2+a,e["i"]+2+b)
     rec[name+"_control_path"]=path_variation(gaps,j+2+a,j+2+b)
    controls.append(rec)
   offsets[str(off)]={"aligned_rows":len(arr),"confirmed_events":len(events),"matched_events":len(controls),
    "control_reuse":len(controls)-len(set(c["control_i"] for c in controls)),
    "control_overlap_pairs":sum(1 for x in range(len(controls)) for y in range(x+1,len(controls)) if abs(controls[x]["control_i"]-controls[y]["control_i"])<27),
    "event_overlap_pairs":sum(1 for x in range(len(events)) for y in range(x+1,len(events)) if abs(events[x]["i"]-events[y]["i"])<27),
    "event_types":{typ:sum(1 for e in events if e["from"]+"->"+e["to"]==typ) for typ in sorted(set(e["from"]+"->"+e["to"] for e in events))},
    "matched_types":{typ:sum(1 for c in controls if c["type"]==typ) for typ in sorted(set(c["type"] for c in controls))},
    "matched":controls}
  out["days"][day]={"provenance":prov,"metrics_rows":len(mr),"valid_gap_rows":len(m),"offsets":offsets}
 # Primary analysis at zero offset; aggregate within each date, then bootstrap dates.
 rng=random.Random(20261224)
 types=["range->down","range->up","down->range","up->range"]
 for h in HORIZONS:
  out["horizons"][h]={}
  for typ in ["all"]+types:
   daily=[]; n_events=n_matched=0
   for day,d in out["days"].items():
    z=d["offsets"]["0"]; ne=z["confirmed_events"] if typ=="all" else z["event_types"].get(typ,0)
    selected=z["matched"] if typ=="all" else [c for c in z["matched"] if c["type"]==typ]
    n_events+=ne; n_matched+=len(selected)
    if not selected:continue
    net=[c[h+"_event_net"]-c[h+"_control_net"] for c in selected]
    path=[c[h+"_event_path"]-c[h+"_control_path"] for c in selected]
    daily.append({"day":day,"matched":len(selected),"net_diff":sum(net)/len(net),"path_diff":sum(path)/len(path)})
   nets=[x["net_diff"] for x in daily]; paths=[x["path_diff"] for x in daily]
   out["horizons"][h][typ]={"confirmed_events":n_events,"matched_events":n_matched,
    "match_coverage":n_matched/n_events if n_events else None,"valid_dates":len(daily),
    "net_daily_median":median(nets) if nets else None,"net_date_bootstrap_95ci":boot_median(nets,rng),
    "net_positive_dates":sum(x>0 for x in nets),"net_negative_dates":sum(x<0 for x in nets),
    "path_daily_median":median(paths) if paths else None,"path_date_bootstrap_95ci":boot_median(paths,rng),
    "path_positive_dates":sum(x>0 for x in paths),"path_negative_dates":sum(x<0 for x in paths),"daily":daily}
 print(json.dumps(out,indent=2))
 (ROOT/"round72-results.json").write_text(json.dumps(out,indent=2))
if __name__=="__main__":main()
