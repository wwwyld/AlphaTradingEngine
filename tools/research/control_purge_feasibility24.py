#!/usr/bin/env python3
"""Round 24: candidate-control feasibility under H2 start purges."""
import argparse
import numpy as np
import pandas as pd

p=argparse.ArgumentParser()
p.add_argument("--price-bars",required=True)
p.add_argument("--manifest",required=True)
p.add_argument("--out-prefix",required=True)
p.add_argument("--seed-start",type=int,default=240624)
p.add_argument("--seeds",type=int,default=20)
a=p.parse_args()

raw=pd.read_csv(a.price_bars,usecols=["timestamp_ms","trade_high","trade_low","trade_close"])
raw["ts"]=pd.to_datetime(raw.timestamp_ms,unit="ms",utc=True)
raw=raw.set_index("ts").sort_index()
h=raw.resample("4h",label="left",closed="left").agg(
 {"trade_high":"max","trade_low":"min","trade_close":"last"}).dropna()
d=raw.resample("1D",label="left",closed="left").agg(
 {"trade_high":"max","trade_low":"min","trade_close":"last"}).dropna()
d["parent_low"]=d.trade_low.rolling(5,min_periods=5).min().shift(3)
d["parent_high"]=d.trade_high.rolling(5,min_periods=5).max().shift(3)
h["mom18"]=h.trade_close/h.trade_close.shift(18)-1
h["direction"]=np.where(h.mom18>0,"uptrend_challenge",
                         np.where(h.mom18<0,"downtrend_challenge",""))
h["day"]=h.index.floor("D")
h=h.join(d[["parent_low","parent_high"]],on="day")
idx={t:i for i,t in enumerate(h.index)}

m=pd.read_csv(a.manifest)
m["timestamp"]=pd.to_datetime(
 m.event_id.str.extract(r"BTC4H-(\d{8}T\d{4}Z)")[0],
 format="%Y%m%dT%H%MZ",utc=True)
eligible=[]; rejected=[]
for r in m.itertuples():
 if r.timestamp not in idx:
  rejected.append((r.event_id,"timestamp_missing")); continue
 i=idx[r.timestamp]; row=h.iloc[i]
 b=row.parent_low if r.direction=="uptrend_challenge" else row.parent_high
 if not np.isfinite(b):
  rejected.append((r.event_id,"boundary_unavailable")); continue
 if i+186>=len(h):
  rejected.append((r.event_id,"right_censored_31d")); continue
 cross=(lambda x:x<=b) if r.direction=="uptrend_challenge" else (lambda x:x>=b)
 if cross(float(row.trade_close)) or any(cross(float(x)) for x in h.trade_close.iloc[i+1:i+7]):
  rejected.append((r.event_id,"broken_before_day1")); continue
 eligible.append({"i":i,"year":r.timestamp.year,"direction":r.direction})
h2idx=np.array([x["i"] for x in eligible],dtype=int)
strata={}
for x in eligible:
 k=(x["year"],x["direction"]); strata[k]=strata.get(k,0)+1

candidate={}
for (year,direction),need in strata.items():
 c=[]
 for i,ts in enumerate(h.index):
  if ts.year!=year or i in set(h2idx) or i+186>=len(h): continue
  row=h.iloc[i]
  if row.direction!=direction: continue
  b=row.parent_low if direction=="uptrend_challenge" else row.parent_high
  if not np.isfinite(b): continue
  cross=(lambda x:x<=b) if direction=="uptrend_challenge" else (lambda x:x>=b)
  if cross(float(row.trade_close)): continue
  if any(cross(float(x)) for x in h.trade_close.iloc[i+1:i+7]): continue
  c.append(i)
 candidate[(year,direction)]=np.asarray(c,dtype=int)

feas=[]
for days in [0,1,3,7,14,21,30]:
 bars=days*6
 for (year,direction),need in sorted(strata.items()):
  c=candidate[(year,direction)]
  n=sum(all(abs(int(i)-j)>=bars for j in h2idx) for i in c)
  feas.append({"purge_days":days,"year":year,"direction":direction,
               "needed":need,"available":n})
pd.DataFrame(feas).to_csv(a.out_prefix+"_strata.csv",index=False)

draws=[]
for days in [3,7,14,30]:
 bars=days*6
 for seed in range(a.seed_start,a.seed_start+a.seeds):
  rng=np.random.default_rng(seed); used=set(); total=0
  for (year,direction),need in sorted(strata.items()):
   c=candidate[(year,direction)]
   c=np.asarray([int(i) for i in c if all(abs(int(i)-j)>=bars for j in h2idx)])
   rng.shuffle(c); chosen=[]
   for i in c:
    if any(abs(int(i)-j)<42 for j in used): continue
    chosen.append(int(i)); used.add(int(i))
    if len(chosen)==need: break
   total+=len(chosen)
  draws.append({"purge_days":days,"seed":seed,"controls_selected":total,
                "controls_required":len(eligible)})
pd.DataFrame(draws).to_csv(a.out_prefix+"_draws.csv",index=False)
print("H2 manifest",len(m),"eligible",len(eligible),"rejected",len(rejected),
      "strata",strata)
print(pd.DataFrame(feas).groupby("purge_days").agg(
 candidates=("available","sum"),needed=("needed","sum")).to_string())
print(pd.DataFrame(draws).groupby("purge_days").controls_selected.agg(
 ["mean","min","max"]).to_string())
