#!/usr/bin/env python3
"""Round 39: ablate OHLC-derived proxy groups over the Round-38 forward setup."""
import argparse
from pathlib import Path
import numpy as np
import pandas as pd
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder, StandardScaler
from sklearn.pipeline import make_pipeline
from sklearn.impute import SimpleImputer
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import log_loss, balanced_accuracy_score

RULES={"15m":"15min","1h":"1h","4h":"4h","1d":"1D"}
WIDTHS={"15m":pd.Timedelta(minutes=15),"1h":pd.Timedelta(hours=1),
        "4h":pd.Timedelta(hours=4),"1d":pd.Timedelta(days=1)}
BASE=list(RULES)
PATH=BASE+[f"lag{i}" for i in range(1,7)]
GROUPS={
 "path_baseline":[],
 "path_plus_momentum":["drawdown_30d","rebound_30d","return_1d","return_7d"],
 "path_plus_volatility":["vol_ratio_1d_30d"],
 "path_plus_cost_cohort":["underwater_share_30d","near_cost_density_30d"],
 "path_plus_momentum_volatility":["drawdown_30d","rebound_30d","return_1d","return_7d","vol_ratio_1d_30d"],
 "path_plus_all":["underwater_share_30d","near_cost_density_30d","drawdown_30d","rebound_30d","vol_ratio_1d_30d","return_1d","return_7d"],
 "path_plus_all_without_momentum":["underwater_share_30d","near_cost_density_30d","vol_ratio_1d_30d"]
}

def build(path):
 raw=pd.read_csv(path,usecols=["timestamp_ms","trade_open","trade_high","trade_low","trade_close"])
 raw["ts"]=pd.to_datetime(raw.timestamp_ms,unit="ms",utc=True); raw=raw.set_index("ts").sort_index()
 states={}
 for tf,rule in RULES.items():
  c=raw.trade_close.resample(rule,label="left",closed="left").last().dropna()
  f=c.ewm(span=20,adjust=False,min_periods=20).mean()
  s=c.ewm(span=50,adjust=False,min_periods=50).mean()
  st=np.where((c>s)&(f>s),"bull",np.where((c<s)&(f<s),"bear","neutral")).astype(object)
  st[f.isna().to_numpy()]="unknown"
  states[tf]=(c.index.asi8+WIDTHS[tf].value,st)
 b=raw.resample("4h",label="left",closed="left").agg({"trade_open":"first","trade_high":"max","trade_low":"min","trade_close":"last"}).dropna()
 c=b.trade_close; pc=c.shift(1)
 tr=pd.concat([b.trade_high-b.trade_low,(b.trade_high-pc).abs(),(b.trade_low-pc).abs()],axis=1).max(axis=1)
 atr=tr.ewm(alpha=1/14,adjust=False,min_periods=14).mean()
 lr=np.log(c/c.shift(1)); vals=c.to_numpy(); av=atr.to_numpy()
 under=np.full(len(c),np.nan); density=under.copy()
 for i,p in enumerate(vals):
  if i>=181 and np.isfinite(av[i]) and p>0:
   h=vals[i-180:i]; under[i]=np.mean(h>p); density[i]=np.mean(np.abs(np.log(h/p))<=.5*av[i]/p)
 feat=pd.DataFrame(index=c.index)
 feat["underwater_share_30d"]=under; feat["near_cost_density_30d"]=density
 feat["drawdown_30d"]=c/c.rolling(180,min_periods=180).max().shift(1)-1
 feat["rebound_30d"]=c/c.rolling(180,min_periods=180).min().shift(1)-1
 feat["vol_ratio_1d_30d"]=lr.rolling(6,min_periods=6).std()/lr.rolling(180,min_periods=180).std()
 feat["return_1d"]=np.log(c/c.shift(6)); feat["return_7d"]=np.log(c/c.shift(42))
 ends,st4=states["4h"]; rows=[]
 for i,t in enumerate(ends):
  if i+6>=len(st4): continue
  ts=pd.Timestamp(t,tz="UTC"); row={"time":ts,"year":ts.year,"target":st4[i+6]}
  for tf,(e,a) in states.items():
   j=np.searchsorted(e,t,side="right")-1; row[tf]=a[j] if j>=0 else "unknown"
  for col in feat.columns: row[col]=feat.iloc[i][col]
  rows.append(row)
 d=pd.DataFrame(rows).sort_values("time").reset_index(drop=True)
 for k in range(1,7): d[f"lag{k}"]=d["4h"].shift(k).fillna("NO_HISTORY")
 d=d[~d[BASE].eq("unknown").any(axis=1)&(d.target!="unknown")].dropna(subset=list(feat.columns)).copy()
 return d

def score(train,test,numeric):
 transforms=[("cat",OneHotEncoder(handle_unknown="ignore"),PATH)]
 if numeric: transforms.append(("num",make_pipeline(SimpleImputer(strategy="median"),StandardScaler()),numeric))
 model=make_pipeline(ColumnTransformer(transforms),LogisticRegression(C=.5,max_iter=2500))
 cols=PATH+numeric; model.fit(train[cols],train.target)
 probs=model.predict_proba(test[cols]); classes=model.named_steps["logisticregression"].classes_
 pred=classes[probs.argmax(1)]
 return log_loss(test.target,probs,labels=classes),balanced_accuracy_score(test.target,pred)

def main():
 p=argparse.ArgumentParser(); p.add_argument("--price-bars",required=True); p.add_argument("--out-dir",default="/tmp/round39"); a=p.parse_args()
 out=Path(a.out_dir); out.mkdir(parents=True,exist_ok=True); data=build(a.price_bars)
 results=[]; phases=[]
 for year in (2025,2026):
  start=pd.Timestamp(f"{year}-01-01",tz="UTC"); end=pd.Timestamp(f"{year+1}-01-01",tz="UTC")
  train=data[data.time+pd.Timedelta(hours=24)<start]; test=data[(data.time>=start)&(data.time<end)]
  for name,cols in GROUPS.items():
   ll,ba=score(train,test,cols); results.append(dict(year=year,model=name,n_train=len(train),n_test=len(test),logloss=ll,balanced_accuracy=ba))
  for phase in range(6):
   thin=data.iloc[phase::6]; tr=thin[thin.time+pd.Timedelta(hours=24)<start]; te=thin[(thin.time>=start)&(thin.time<end)]
   for name,cols in GROUPS.items():
    ll,ba=score(tr,te,cols); phases.append(dict(phase=phase,year=year,model=name,n_test=len(te),logloss=ll,balanced_accuracy=ba))
 r=pd.DataFrame(results); q=pd.DataFrame(phases); r.to_csv(out/"round39_forward.csv",index=False); q.to_csv(out/"round39_phases.csv",index=False)
 print("N",len(data),"years",data.year.value_counts().sort_index().to_dict()); print(r.to_string(index=False))
 for year in (2025,2026):
  m=q[q.year==year].pivot(index="phase",columns="model",values="logloss"); print("\nPHASE",year)
  for name in GROUPS:
   delta=m[name]-m["path_baseline"]
   print(name,"mean",round(delta.mean(),6),"wins",int((delta<0).sum()),"/6","range",round(delta.min(),6),round(delta.max(),6))
if __name__=="__main__": main()
