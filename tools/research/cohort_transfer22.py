#!/usr/bin/env python3
"""Round 22: leakage-safe H2/control calibration transfer.

Requires the exact Round-09 panel and raw price bars. This script deliberately
fails if a calibration label window is not fully mature before the test period.
It uses prior-year quarter-wise OOF base predictions, then applies a 30d
label-maturity plus 30d event-start purge before fitting calibration offsets.

Usage:
 python tools/research/cohort_transfer22.py --price-bars G40_price_bars_1m.csv \
   --event-panel control_sample09_panel.csv --output-prefix cohort_transfer22
"""
import argparse
import numpy as np
import pandas as pd
from scipy.special import expit, logit
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder, StandardScaler
from sklearn.pipeline import make_pipeline
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import roc_auc_score, brier_score_loss, log_loss

p=argparse.ArgumentParser()
p.add_argument('--price-bars',required=True)
p.add_argument('--event-panel',required=True)
p.add_argument('--output-prefix',default='cohort_transfer22')
p.add_argument('--bootstrap',type=int,default=2000)
a=p.parse_args()

raw=pd.read_csv(a.price_bars,usecols=['timestamp_ms','trade_high','trade_low','trade_close'])
raw['ts']=pd.to_datetime(raw.timestamp_ms,unit='ms',utc=True); raw=raw.set_index('ts')
d=raw.resample('1D',label='left',closed='left').agg(
 {'trade_high':'max','trade_low':'min','trade_close':'last'}).dropna()
ema=d.trade_close.ewm(span=200,adjust=False,min_periods=200).mean()
sl=ema/ema.shift(30)-1
reg=pd.Series(np.select([(d.trade_close>ema)&(sl>0),(d.trade_close<ema)&(sl<0)],
 ['bull','bear'],default='transition'),index=d.index).shift(1)

r=pd.read_csv(a.event_panel,parse_dates=['timestamp'])
r['event_start']=pd.to_datetime(r.timestamp,utc=True)
r['obs_time']=r.event_start+pd.to_timedelta(r.day,unit='D')
r['label_end']=r.event_start+pd.Timedelta(days=30)
r['regime']=reg.reindex(r.obs_time.dt.floor('D')).to_numpy()
r=r.dropna(subset=['regime','dist','day','y']).copy()
r['ek']=r.cohort.astype(str)+'|'+r.event_id.astype(str)
num=['dist','day']; cat=['direction','cohort','regime']

def fit(t):
 prep=ColumnTransformer([('num',StandardScaler(),num),
  ('cat',OneHotEncoder(handle_unknown='ignore'),cat)])
 m=make_pipeline(prep,LogisticRegression(C=.1,max_iter=4000))
 m.fit(t[num+cat],t.y)
 return m

def band(x):
 return pd.cut(x,[0,.02,.05,1],labels=['near_0_2','mid_2_5','far_5p'],
               right=False,include_lowest=True)

def offsets(cal):
 c=cal.copy(); c['band']=band(c.dist)
 glob=logit(np.clip(c.y.mean(),1e-6,1-1e-6))-logit(
       np.clip(c.p_oof.mean(),1e-6,1-1e-6))
 out={}
 for b,g in c.groupby('band',observed=True):
  delta=logit(np.clip(g.y.mean(),1e-6,1-1e-6))-logit(
         np.clip(g.p_oof.mean(),1e-6,1-1e-6))
  out[str(b)]={'delta':float(delta),'events':int(g.ek.nunique())}
 return float(glob),out

def apply(t,glob,out,k=20):
 bb=band(t.dist).astype(str)
 delta=np.array([glob+out[b]['events']/(out[b]['events']+k)*
    (out[b]['delta']-glob) if b in out else glob for b in bb])
 return expit(logit(np.clip(t.raw.to_numpy(),1e-6,1-1e-6))+delta)

metrics=[]; bands=[]; bootrows=[]; audit=[]
for year in [2025,2026]:
 start=pd.Timestamp(f'{year}-01-01',tz='UTC')
 end=pd.Timestamp(f'{year+1}-01-01',tz='UTC')
 # OOF calibration predictions: each quarter is predicted by data strictly
 # earlier than quarter start minus a 30-day event-start purge.
 parts=[]
 for q in range(1,5):
  qs=pd.Timestamp(f'{year-1}-{(q-1)*3+1:02d}-01',tz='UTC')
  qe=qs+pd.DateOffset(months=3)
  trq=r[r.event_start<qs-pd.Timedelta(days=30)].copy()
  cq=r[(r.event_start>=qs)&(r.event_start<qe)].copy()
  if trq.y.nunique()<2 or cq.empty: continue
  mq=fit(trq); cq['p_oof']=mq.predict_proba(cq[num+cat])[:,1]
  parts.append(cq)
 if not parts: raise RuntimeError(f'No OOF calibration data for {year}')
 cal_all=pd.concat(parts,ignore_index=True)
 # Critical: labels must mature before test starts, then leave 30d purge.
 maturity_cut=start-pd.Timedelta(days=30)
 cal=cal_all[cal_all.label_end<maturity_cut].copy()
 if cal.empty: raise RuntimeError(f'No mature calibration rows for {year}')
 if not (cal.label_end.max()<maturity_cut):
  raise AssertionError('Calibration labels overlap the test purge window')
 train=r[r.event_start<start-pd.Timedelta(days=30)].copy()
 test=r[(r.event_start>=start)&(r.event_start<end)].copy()
 test=test[test.label_end<=r.obs_time.max()+pd.Timedelta(days=1)].copy()
 if train.y.nunique()<2 or test.y.nunique()<2: continue
 m=fit(train); test['raw']=m.predict_proba(test[num+cat])[:,1]
 sources={'pooled':cal,'H2_only':cal[cal.cohort.astype(str).str.lower()=='h2'],
          'control_only':cal[cal.cohort.astype(str).str.lower()=='control']}
 audit.append({'year':year,'calibration_events_all_oof':cal_all.ek.nunique(),
  'calibration_rows_all_oof':len(cal_all),'calibration_events_mature':cal.ek.nunique(),
  'calibration_rows_mature':len(cal),'latest_calibration_event_start':cal.event_start.max(),
  'latest_calibration_label_end':cal.label_end.max(),
  'test_start':start,'test_events':test.ek.nunique(),'test_rows':len(test),
  'test_positive_events':int(test.groupby('ek').y.max().sum())})
 for source,c in sources.items():
  if c.ek.nunique()<8 or c.y.nunique()<2: continue
  glob,out=offsets(c)
  for target in ['pooled','H2','control']:
   t=test if target=='pooled' else test[test.cohort.astype(str).str.lower()==target]
   if t.ek.nunique()<5 or t.y.nunique()<2: continue
   pred_map={'raw':t.raw.to_numpy(),
     'global':expit(logit(np.clip(t.raw.to_numpy(),1e-6,1-1e-6))+glob),
     'distance_3band_k20':apply(t,glob,out,20)}
   for method,pp in pred_map.items():
    metrics.append({'year':year,'calibration_source':source,'test_cohort':target,
     'method':method,'events':t.ek.nunique(),'rows':len(t),
     'positive_events':int(t.groupby('ek').y.max().sum()),
     'auc':roc_auc_score(t.y,pp),'brier':brier_score_loss(t.y,pp),
     'logloss':log_loss(t.y,pp,labels=[0,1]),
     'observed':t.y.mean(),'predicted':pp.mean()})
    z=t.copy(); z['p']=pp; z['band']=band(z.dist)
    for b,g in z.groupby('band',observed=True):
     bands.append({'year':year,'calibration_source':source,'test_cohort':target,
      'method':method,'band':str(b),'rows':len(g),'events':g.ek.nunique(),
      'positive_events':int(g.groupby('ek').y.max().sum()),
      'observed':g.y.mean(),'predicted':g.p.mean()})
   # Whole-event paired bootstrap for corrected minus raw scores.
   t0=t.reset_index(drop=True)
   groups=[g.index.to_numpy() for _,g in t0.groupby('ek')]
   rng=np.random.default_rng(220000+year+len(source)+len(target))
   db=[]; dl=[]
   for _ in range(a.bootstrap):
    chosen=rng.integers(0,len(groups),len(groups))
    ix=np.concatenate([groups[j] for j in chosen])
    yy=t0.y.to_numpy()[ix]
    pp=apply(t0.iloc[ix],glob,out,20)
    rawp=t0.raw.to_numpy()[ix]
    db.append(brier_score_loss(yy,pp)-brier_score_loss(yy,rawp))
    dl.append(log_loss(yy,pp,labels=[0,1])-log_loss(yy,rawp,labels=[0,1]))
   bootrows.append({'year':year,'calibration_source':source,'test_cohort':target,
    'bootstrap_reps':a.bootstrap,'delta_brier_mean':np.mean(db),
    'delta_brier_low':np.quantile(db,.025),'delta_brier_high':np.quantile(db,.975),
    'delta_logloss_mean':np.mean(dl),'delta_logloss_low':np.quantile(dl,.025),
    'delta_logloss_high':np.quantile(dl,.975)})
pd.DataFrame(metrics).to_csv(a.output_prefix+'_metrics.csv',index=False)
pd.DataFrame(bands).to_csv(a.output_prefix+'_bands.csv',index=False)
pd.DataFrame(bootrows).to_csv(a.output_prefix+'_bootstrap.csv',index=False)
pd.DataFrame(audit).to_csv(a.output_prefix+'_time_audit.csv',index=False)
print('TIME AUDIT'); print(pd.DataFrame(audit).to_string(index=False))
print('METRICS'); print(pd.DataFrame(metrics).to_string(index=False))
print('WHOLE-EVENT BOOTSTRAP'); print(pd.DataFrame(bootrows).to_string(index=False))
