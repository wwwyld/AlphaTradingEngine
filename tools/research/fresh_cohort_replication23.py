#!/usr/bin/env python3
"""Fresh H2/control cohort replication (Round 23).

This is not a reconstruction of the missing Round-09 control draw.
Requires pandas/numpy. Input OHLC CSV and H2 event manifest.
"""
import argparse
import numpy as np
import pandas as pd
from pathlib import Path

ap=argparse.ArgumentParser()
ap.add_argument("--price-bars",required=True)
ap.add_argument("--manifest",required=True)
ap.add_argument("--out-prefix",required=True)
ap.add_argument("--seed-start",type=int,default=240624)
ap.add_argument("--seeds",type=int,default=20)
ap.add_argument("--bootstrap",type=int,default=2000)
a=ap.parse_args()

raw=pd.read_csv(a.price_bars,usecols=["timestamp_ms","trade_open","trade_high","trade_low","trade_close"])
raw["ts"]=pd.to_datetime(raw.timestamp_ms,unit="ms",utc=True)
raw=raw.set_index("ts").sort_index()
h=raw.resample("4h",label="left",closed="left").agg(
 {"trade_open":"first","trade_high":"max","trade_low":"min","trade_close":"last"}).dropna()
d=raw.resample("1D",label="left",closed="left").agg(
 {"trade_open":"first","trade_high":"max","trade_low":"min","trade_close":"last"}).dropna()
d["parent_low"]=d.trade_low.rolling(5,min_periods=5).min().shift(3)
d["parent_high"]=d.trade_high.rolling(5,min_periods=5).max().shift(3)
h["mom18"]=h.trade_close/h.trade_close.shift(18)-1
h["direction"]=np.where(h.mom18>0,"uptrend_challenge",
                         np.where(h.mom18<0,"downtrend_challenge",""))
h["day"]=h.index.floor("D")
h=h.join(d[["parent_low","parent_high"]],on="day")
prev=h.trade_close.shift(1)
tr=pd.concat([h.trade_high-h.trade_low,(h.trade_high-prev).abs(),
              (h.trade_low-prev).abs()],axis=1).max(axis=1)
h["atr14"]=tr.ewm(alpha=1/14,adjust=False,min_periods=14).mean()

manifest=pd.read_csv(a.manifest)
manifest["timestamp"]=pd.to_datetime(
 manifest.event_id.str.extract(r"BTC4H-(\d{8}T\d{4}Z)")[0],
 format="%Y%m%dT%H%MZ",utc=True)
idxmap={t:i for i,t in enumerate(h.index)}

def build_event(ts,direction,cohort,event_id):
 if ts not in idxmap:return None,"timestamp_missing"
 i=idxmap[ts]; row=h.iloc[i]
 boundary=row.parent_low if direction=="uptrend_challenge" else row.parent_high
 if not np.isfinite(boundary):return None,"boundary_unavailable"
 if i+31*6>=len(h):return None,"right_censored_31d"
 cross=(lambda x:x<=boundary) if direction=="uptrend_challenge" else (lambda x:x>=boundary)
 if cross(float(row.trade_close)):return None,"already_broken_at_start"
 if any(cross(float(x)) for x in h.trade_close.iloc[i+1:i+7]):
  return None,"broken_before_day1"
 out=[]
 for day in range(1,31):
  oi=i+day*6
  close=float(h.trade_close.iloc[oi])
  dist=abs(close-float(boundary))/close
  y=int(any(cross(float(x)) for x in h.trade_close.iloc[oi+1:oi+7].to_numpy()))
  atr=float(h.atr14.iloc[oi]) if np.isfinite(h.atr14.iloc[oi]) else np.nan
  out.append({"timestamp":ts.isoformat(),"cohort":cohort,"event_id":event_id,
   "direction":direction,"day":day,"dist":dist,"y":y,"boundary":float(boundary),
   "obs_timestamp":h.index[oi].isoformat(),"obs_close":close,"atr14":atr,
   "distance_atr":dist/(atr/close) if np.isfinite(atr) and atr>0 else np.nan})
  if y:break
 return out,None

h2_rows=[]; h2_ok=[]; h2_reject=[]
for r in manifest.itertuples():
 rows,reason=build_event(r.timestamp,r.direction,"H2",r.event_id)
 if reason:h2_reject.append({"event_id":r.event_id,"reason":reason})
 else:
  h2_rows.extend(rows)
  h2_ok.append({"event_id":r.event_id,"timestamp":r.timestamp,
                "direction":r.direction,"year":r.timestamp.year})
strata={}
for x in h2_ok:
 key=(x["year"],x["direction"]); strata[key]=strata.get(key,0)+1
h2_starts={idxmap[x["timestamp"]] for x in h2_ok}
candidate_pool={}
for (year,direction),need in strata.items():
 cand=[]
 for i,ts in enumerate(h.index):
  if ts.year!=year or i in h2_starts or i+31*6>=len(h):continue
  row=h.iloc[i]
  if row.direction!=direction:continue
  boundary=row.parent_low if direction=="uptrend_challenge" else row.parent_high
  if not np.isfinite(boundary):continue
  cross=(lambda x:x<=boundary) if direction=="uptrend_challenge" else (lambda x:x>=boundary)
  if cross(float(row.trade_close)):continue
  if any(cross(float(z)) for z in h.trade_close.iloc[i+1:i+7]):continue
  cand.append(i)
 candidate_pool[(year,direction)]=np.array(cand,dtype=int)

def summarize(panel,seed):
 ev=panel.groupby(["cohort","event_id"]).agg(
  rows=("y","size"),positive_rows=("y","sum"),ever_positive=("y","max")).reset_index()
 ev["event_hazard"]=ev.positive_rows/ev.rows
 out={"seed":seed}
 for c in ["H2","control"]:
  g=panel[panel.cohort==c]; e=ev[ev.cohort==c]
  out.update({c+"_events":len(e),c+"_rows":len(g),c+"_row_hazard":g.y.mean(),
   c+"_equal_event_hazard":e.event_hazard.mean(),
   c+"_positive_events":int(e.ever_positive.sum()),
   c+"_median_exposure_rows":float(e.rows.median())})
 return out,ev

seed_metrics=[]; base_panel=None; base_ev=None; base_controls=None
for seed in range(a.seed_start,a.seed_start+a.seeds):
 rng=np.random.default_rng(seed); used=set(); control_rows=[]; selected=[]; shortfalls=[]
 for (year,direction),need in sorted(strata.items()):
  cand=candidate_pool[(year,direction)].copy(); rng.shuffle(cand); chosen=[]
  for j in cand:
   if any(abs(int(j)-k)<42 for k in used):continue
   chosen.append(int(j)); used.add(int(j))
   if len(chosen)==need:break
  if len(chosen)<need:
   shortfalls.append({"year":year,"direction":direction,"needed":need,"available":len(chosen)})
  for j in chosen:
   ts=h.index[j]; eid=f"CTRL23-{ts.strftime('%Y%m%dT%H%MZ')}"
   rows,reason=build_event(ts,direction,"control",eid)
   if reason:continue
   control_rows.extend(rows)
   selected.append({"event_id":eid,"timestamp":ts.isoformat(),
                    "direction":direction,"year":year})
 panel=pd.DataFrame(h2_rows+control_rows)
 sm,ev=summarize(panel,seed)
 sm["control_shortfall_events"]=sum(x["needed"]-x["available"] for x in shortfalls)
 sm["control_shortfall_strata"]=len(shortfalls)
 seed_metrics.append(sm)
 if seed==a.seed_start:
  base_panel=panel; base_ev=ev; base_controls=pd.DataFrame(selected)
 print(seed,sm["control_events"],sm["control_row_hazard"],
       sm["control_equal_event_hazard"],"shortfalls",len(shortfalls))

outp=Path(a.out_prefix); outp.parent.mkdir(parents=True,exist_ok=True)
base_panel.to_csv(str(outp)+"_panel.csv",index=False)
base_ev.to_csv(str(outp)+"_events.csv",index=False)
base_controls.to_csv(str(outp)+"_controls.csv",index=False)
pd.DataFrame(h2_reject).to_csv(str(outp)+"_h2_rejections.csv",index=False)
metrics=pd.DataFrame(seed_metrics)
metrics.to_csv(str(outp)+"_seed_sensitivity.csv",index=False)
base_panel["dist_band"]=pd.cut(base_panel.dist,[0,.02,.05,.10,.20,1],
 labels=["0-2%","2-5%","5-10%","10-20%","20%+"],
 right=False,include_lowest=True)
base_panel.groupby(["cohort","dist_band"],observed=True).agg(
 rows=("y","size"),events=("event_id","nunique"),positive_rows=("y","sum"),
 row_hazard=("y","mean")).reset_index().to_csv(
 str(outp)+"_distance_bands.csv",index=False)
print("H2 eligible",len(h2_ok),"rejected",len(h2_reject),"manifest",len(manifest))
print("H2 rejection reasons",pd.DataFrame(h2_reject).reason.value_counts().to_dict())
print("Seed sensitivity")
print(metrics.drop(columns="seed").agg(["mean","std","min","median","max"]).to_string())
print("Canonical metrics")
print(metrics.iloc[0].to_string())
print("Distance bands")
print(pd.read_csv(str(outp)+"_distance_bands.csv").to_string(index=False))

# Stratified event-cluster bootstrap: resample complete events within year x direction.
E=base_panel.copy()
E["year"]=pd.to_datetime(E.timestamp,utc=True).dt.year
E=E.groupby(["cohort","event_id","year","direction"]).agg(
 rows=("y","size"),positive_rows=("y","sum"),ever_positive=("y","max")).reset_index()
E["event_hazard"]=E.positive_rows/E.rows
strata_keys=list(E[["year","direction"]].drop_duplicates().itertuples(index=False,name=None))
groups={(c,y,d):E[(E.cohort==c)&(E.year==y)&(E.direction==d)]
        for c in ["H2","control"] for y,d in strata_keys}
rng=np.random.default_rng(230023); boot=[]
for b in range(a.bootstrap):
 vals={}
 for c in ["H2","control"]:
  parts=[]
  for y,d in strata_keys:
   g=groups[(c,y,d)]
   if len(g):parts.append(g.iloc[rng.integers(0,len(g),len(g))])
  z=pd.concat(parts)
  vals[c]=(z.ever_positive.mean(),z.event_hazard.mean(),
           z.positive_rows.sum()/z.rows.sum())
 boot.append({"rep":b,
  "delta_event_positive_share_control_minus_H2":vals["control"][0]-vals["H2"][0],
  "delta_equal_event_hazard_control_minus_H2":vals["control"][1]-vals["H2"][1],
  "delta_row_hazard_control_minus_H2":vals["control"][2]-vals["H2"][2]})
boot=pd.DataFrame(boot)
boot.to_csv(str(outp)+"_event_cluster_bootstrap.csv",index=False)
bs=[]
for col in boot.columns[1:]:
 q=boot[col].quantile([.025,.5,.975])
 bs.append({"metric":col,"mean":boot[col].mean(),"q025":q.loc[.025],
            "median":q.loc[.5],"q975":q.loc[.975]})
pd.DataFrame(bs).to_csv(str(outp)+"_event_cluster_bootstrap_summary.csv",index=False)
print("Bootstrap summary")
print(pd.DataFrame(bs).to_string(index=False))

# Temporal overlap diagnostic: nearest control-to-H2 event start.
starts=base_controls.copy(); starts["timestamp"]=pd.to_datetime(starts.timestamp,utc=True)
h2starts=pd.to_datetime(pd.Series([x["timestamp"] for x in h2_ok]),utc=True)
nearest=[]
for row in starts.itertuples():
 gaps=(h2starts-row.timestamp).abs().dt.total_seconds()/86400
 nearest.append({"control_event_id":row.event_id,
                 "nearest_h2_event_gap_days":float(gaps.min())})
near=pd.DataFrame(nearest)
near.to_csv(str(outp)+"_cross_cohort_nearest.csv",index=False)
print("Nearest H2 gap days",near.nearest_h2_event_gap_days.min(),
      near.nearest_h2_event_gap_days.median(),near.nearest_h2_event_gap_days.quantile(.9))

# Feasibility audit for an H2 +/- 31-day control purge (186 four-hour bars).
purged=[]
for (year,direction),need in sorted(strata.items()):
 cand=candidate_pool[(year,direction)]
 keep=[int(i) for i in cand if all(abs(int(i)-j)>=186 for j in h2_starts)]
 purged.append({"year":year,"direction":direction,"needed":need,
                "available_after_31d_h2_purge":len(keep)})
pd.DataFrame(purged).to_csv(str(outp)+"_purged_control_feasibility.csv",index=False)
print("31d-purged control feasibility",pd.DataFrame(purged).to_dict("records"))
