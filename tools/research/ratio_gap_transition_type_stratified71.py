# Round 71 execution entrypoint; see report for design and limitations.
#!/usr/bin/env python3
"""Round 71: transition-type-stratified analysis of the Round 70 joint-matched design."""
import csv,io,json,math,hashlib,urllib.request,zipfile,random
from datetime import datetime,timezone
from pathlib import Path
from statistics import median
ROOT=Path("/tmp/round71"); ROOT.mkdir(parents=True,exist_ok=True)
DAYS=["2024-01-15","2024-01-20","2024-02-07","2024-02-15","2024-03-14","2024-03-15","2024-04-15","2024-04-21","2024-05-15","2024-05-16","2024-06-15","2024-06-23","2024-07-06","2024-07-15","2024-08-15","2024-08-21","2024-09-12","2024-09-15","2024-10-15","2024-10-23","2024-11-15","2024-11-18","2024-12-01","2024-12-15","2025-01-15","2025-01-28","2025-02-15","2025-02-27","2025-03-15","2025-03-26","2025-04-15","2025-04-25","2025-05-15","2025-05-20","2025-06-07","2025-06-15","2025-07-14","2025-07-15","2025-08-15","2025-08-17","2025-09-15","2025-09-28","2025-10-03","2025-10-15","2025-11-10","2025-11-15","2025-12-15","2025-12-21","2026-01-15","2026-01-28","2026-02-15","2026-02-27","2026-03-14","2026-03-15","2026-04-15","2026-04-17","2026-05-08","2026-05-15","2026-06-15","2026-06-23","2026-07-10","2026-07-15","2026-08-05","2026-08-15","2026-09-15","2026-09-16","2026-10-03","2026-10-15","2026-11-14","2026-11-15","2026-12-15","2026-12-17"]
BASE="https://data.binance.vision/data/futures/um/daily"
FIELDS=["count_long_short_ratio","count_toptrader_long_short_ratio","sum_toptrader_long_short_ratio"]
def get(url):
 req=urllib.request.Request(url,headers={"User-Agent":"AlphaTradingEngine-research/round67"})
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
def main():
 out={"round":71,"method":"Round 70 joint volatility/absolute-return matching, stratified by transition type","days":{},"limitations":[
  "Metrics fields remain candidate mappings; historical REST row-level reconciliation is incomplete.",
  "Metrics observation time and earliest public availability are not certified; -5m/0m/+5m are sensitivity offsets only.",
  "The ratio gap is relative composition, not absolute exposure or participant identity.",
  "Events and controls are observational, serially dependent, and clustered by date; no causal or predictive claim."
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
  k.sort()
  closes=[x[1] for x in k]
  price={}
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
   events=[]
   for i in range(6,len(arr)-6):
    s=arr[i]["state"]
    if s==arr[i-1]["state"] or arr[i+1]["state"]!=s or arr[i+2]["state"]!=s:continue
    # Require the prior state itself to have persisted for at least 3 bars.
    old=arr[i-1]["state"]
    if arr[i-2]["state"]!=old or arr[i-3]["state"]!=old:continue
    # avoid overlapping transition windows
    if events and i-events[-1]["i"]<13:continue
    events.append({"i":i,"from":old,"to":s,"rv":arr[i]["rv"],
      "absret":abs(arr[i]["ret"]),"pre_delta":arr[i-1]["gap"]-arr[i-6]["gap"],
      "post_delta":arr[i+6]["gap"]-arr[i+1]["gap"]})
   # Match each event to a same-day stable control in the same pre-event state,
   # with closest trailing volatility; controls cannot overlap an event window.
   # Global greedy matching: one control per event, no control reuse, and
   # selected control centers at least 13 bars apart (non-overlapping 13-bar windows).
   rv_mean=sum(x["rv"] for x in arr)/len(arr)
   absret_mean=sum(abs(x["ret"]) for x in arr)/len(arr)
   rv_sd=math.sqrt(sum((x["rv"]-rv_mean)**2 for x in arr)/len(arr)) or 1.0
   absret_sd=math.sqrt(sum((abs(x["ret"])-absret_mean)**2 for x in arr)/len(arr)) or 1.0
   candidates=[]
   for ei,e in enumerate(events):
    for j in range(6,len(arr)-6):
     if arr[j-1]["state"]!=e["from"]:continue
     if any(arr[q]["state"]!=e["from"] for q in range(j-6,j+7)):continue
     if any(abs(j-v["i"])<13 for v in events):continue
     distance=math.sqrt(((arr[j]["rv"]-e["rv"])/rv_sd)**2+((abs(arr[j]["ret"])-e["absret"])/absret_sd)**2)
     candidates.append((distance,ei,j))
   controls=[]; used_events=set(); used_control_centers=[]
   for distance,ei,j in sorted(candidates):
    if ei in used_events or any(abs(j-x)<13 for x in used_control_centers):continue
    used_events.add(ei); used_control_centers.append(j)
    e=events[ei]
    controls.append({"event_i":e["i"],"control_i":j,"joint_match_distance":distance,"transition_type":e["from"]+"->"+e["to"],
      "event_pre_abs":abs(e["pre_delta"]),"event_post_abs":abs(e["post_delta"]),
      "pre_delta":arr[j-1]["gap"]-arr[j-6]["gap"],
      "post_delta":arr[j+6]["gap"]-arr[j+1]["gap"]})
   def avg(v):return sum(v)/len(v) if v else None
   offsets[str(off)]={"aligned_rows":len(arr),"confirmed_transitions":len(events),"matched_controls":len(controls),
    "transition_types":{f"{a['from']}->{a['to']}":sum(1 for e in events if e["from"]==a["from"] and e["to"]==a["to"]) for a in events},
    "event_pre_abs_gap_change_mean":avg([abs(e["pre_delta"]) for e in events]),
    "control_pre_abs_gap_change_mean":avg([abs(c["pre_delta"]) for c in controls]),
    "event_post_abs_gap_change_mean":avg([abs(e["post_delta"]) for e in events]),
    "control_post_abs_gap_change_mean":avg([abs(c["post_delta"]) for c in controls]),
    "matched_events":len(controls),
    "control_reuse_count":len(controls)-len(set(c["control_i"] for c in controls)),
    "control_overlapping_pairs":sum(1 for a in range(len(controls)) for b in range(a+1,len(controls)) if abs(controls[a]["control_i"]-controls[b]["control_i"])<13),
    "matched_event_pre_abs_gap_change_mean":avg([c["event_pre_abs"] for c in controls]),
    "matched_control_pre_abs_gap_change_mean":avg([abs(c["pre_delta"]) for c in controls]),
    "matched_event_post_abs_gap_change_mean":avg([c["event_post_abs"] for c in controls]),
    "matched_control_post_abs_gap_change_mean":avg([abs(c["post_delta"]) for c in controls]),
    "median_joint_match_distance":median([c["joint_match_distance"] for c in controls]) if controls else None,
    "matched_transition_type_counts":{typ:sum(1 for c in controls if c["transition_type"]==typ) for typ in sorted(set(c["transition_type"] for c in controls))},
    "event_transition_type_counts":{typ:sum(1 for e in events if e["from"]+"->"+e["to"]==typ) for typ in sorted(set(e["from"]+"->"+e["to"] for e in events))},
    "matched_transition_type_details":{typ:{
      "matched":sum(1 for c in controls if c["transition_type"]==typ),
      "event_post_abs_mean":avg([c["event_post_abs"] for c in controls if c["transition_type"]==typ]),
      "control_post_abs_mean":avg([abs(c["post_delta"]) for c in controls if c["transition_type"]==typ]),
      "post_abs_difference_mean":avg([c["event_post_abs"]-abs(c["post_delta"]) for c in controls if c["transition_type"]==typ]),
      "event_pre_abs_mean":avg([c["event_pre_abs"] for c in controls if c["transition_type"]==typ]),
      "control_pre_abs_mean":avg([abs(c["pre_delta"]) for c in controls if c["transition_type"]==typ]),
      "pre_abs_difference_mean":avg([c["event_pre_abs"]-abs(c["pre_delta"]) for c in controls if c["transition_type"]==typ])
    } for typ in sorted(set(c["transition_type"] for c in controls))},
    "event_pre_signed_gap_change_mean":avg([e["pre_delta"] for e in events]),
    "control_pre_signed_gap_change_mean":avg([c["pre_delta"] for c in controls]),
    "event_post_signed_gap_change_mean":avg([e["post_delta"] for e in events]),
    "control_post_signed_gap_change_mean":avg([c["post_delta"] for c in controls])}
  out["days"][day]={"provenance":prov,"metrics_rows":len(mr),"valid_gap_rows":len(m),"offset_sensitivity":offsets}
 # Type-stratified inference: summarize within each date first, then bootstrap dates.
 out["transition_type_summary"]={}
 all_types=sorted(set(t for d in out["days"].values() for t in d["offset_sensitivity"]["0"].get("event_transition_type_counts",{})))
 rng=random.Random(20261224)
 for typ in all_types:
  daily=[]; total_events=0; total_matched=0
  for day,d in out["days"].items():
   z=d["offset_sensitivity"]["0"]
   ne=z.get("event_transition_type_counts",{}).get(typ,0)
   detail=z.get("matched_transition_type_details",{}).get(typ)
   nm=detail["matched"] if detail else 0
   total_events+=ne; total_matched+=nm
   if detail and detail["post_abs_difference_mean"] is not None:
    daily.append({"day":day,"post_diff":detail["post_abs_difference_mean"],"pre_diff":detail["pre_abs_difference_mean"],"matched":nm})
  vals=[x["post_diff"] for x in daily]
  pre=[x["pre_diff"] for x in daily]
  boots=[]
  if vals:
   for _ in range(20000):
    sample=[vals[rng.randrange(len(vals))] for _ in vals]
    boots.append(sorted(sample)[len(sample)//2] if len(sample)%2 else (sorted(sample)[len(sample)//2-1]+sorted(sample)[len(sample)//2])/2)
  boots.sort()
  out["transition_type_summary"][typ]={
   "confirmed_events":total_events,"matched_events":total_matched,
   "match_coverage":total_matched/total_events if total_events else None,
   "valid_dates":len(vals),"post_daily_median_event_minus_control":median(vals) if vals else None,
   "post_date_bootstrap_95ci":[boots[int(.025*len(boots))],boots[min(len(boots)-1,int(.975*len(boots)))]] if boots else None,
   "positive_dates":sum(v>0 for v in vals),"negative_dates":sum(v<0 for v in vals),
   "pre_daily_median_event_minus_control":median(pre) if pre else None,
   "daily_values":daily
  }
 # Aggregate by day: do not pretend every 5m event is independent.
 out["cross_day_summary"]={}
 for off in ["-300000","0","300000"]:
  for key in ["confirmed_transitions","matched_controls","matched_events","control_reuse_count","control_overlapping_pairs","matched_event_pre_abs_gap_change_mean","matched_control_pre_abs_gap_change_mean","matched_event_post_abs_gap_change_mean","matched_control_post_abs_gap_change_mean","median_joint_match_distance"]:
   vals=[x["offset_sensitivity"][off][key] for x in out["days"].values() if x["offset_sensitivity"][off][key] is not None]
   out["cross_day_summary"].setdefault(off,{})[key]={"days":len(vals),"median":median(vals) if vals else None,"sum":sum(vals) if vals else 0}
 (ROOT/"round70-results.json").write_text(json.dumps(out,indent=2))
 print(json.dumps(out,indent=2))
if __name__=="__main__":main()
