#!/usr/bin/env python3
"""Round 20: cross-transfer distance calibration between H2 and control cohorts."""
import pandas as pd, numpy as np
from scipy.special import expit, logit
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder, StandardScaler
from sklearn.pipeline import make_pipeline
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import roc_auc_score, brier_score_loss, log_loss

P='G40_price_bars_1m.csv'; E='control_sample09_panel.csv'
raw=pd.read_csv(P,usecols=['timestamp_ms','trade_high','trade_low','trade_close'])
raw['ts']=pd.to_datetime(raw.timestamp_ms,unit='ms',utc=True); raw=raw.set_index('ts')
d=raw.resample('1D',label='left',closed='left').agg(
 {'trade_high':'max','trade_low':'min','trade_close':'last'}).dropna()
ema=d.trade_close.ewm(span=200,adjust=False,min_periods=200).mean()
sl=ema/ema.shift(30)-1
reg=pd.Series(np.select([(d.trade_close>ema)&(sl>0),(d.trade_close<ema)&(sl<0)],
 ['bull','bear'],default='transition'),index=d.index).shift(1)
r=pd.read_csv(E,parse_dates=['timestamp'])
r['event_start']=pd.to_datetime(r.timestamp,utc=True)
r['obs_time']=r.event_start+pd.to_timedelta(r.day,unit='D')
r['regime']=reg.reindex(r.obs_time.dt.floor('D')).to_numpy()
r=r.dropna(subset=['regime']).copy()
r['ek']=r.cohort.astype(str)+'|'+r.event_id.astype(str)
num=['dist','day']; cat=['direction','cohort','regime']
def fit(t):
 prep=ColumnTransformer([('num',StandardScaler(),num),
  ('cat',OneHotEncoder(handle_unknown='ignore'),cat)])
 m=make_pipeline(prep,LogisticRegression(C=.1,max_iter=4000))
 m.fit(t[num+cat],t.y); return m
def band(x):
 return pd.cut(x,[0,.02,.05,1],labels=['near_0_2','mid_2_5','far_5p'],
               right=False,include_lowest=True)
def get_offsets(cal):
 c=cal.copy(); c['band']=band(c.dist)
 glob=logit(np.clip(c.y.mean(),1e-6,1-1e-6))-logit(
  np.clip(c.p_oof.mean(),1e-6,1-1e-6))
 off={}
 for b,g in c.groupby('band',observed=True):
  delta=logit(np.clip(g.y.mean(),1e-6,1-1e-6))-logit(
   np.clip(g.p_oof.mean(),1e-6,1-1e-6))
  off[str(b)]={'delta':delta,'events':g.ek.nunique()}
 return glob,off
def calibrate(t,glob,off,k=20):
 bb=band(t.dist).astype(str)
 delta=np.array([glob+off[b]['events']/(off[b]['events']+k)*
  (off[b]['delta']-glob) if b in off else glob for b in bb])
 return expit(logit(np.clip(t.raw.to_numpy(),1e-6,1-1e-6))+delta)

metrics=[]; band_rows=[]; boot_rows=[]
for year in [2025,2026]:
 parts=[]; cy=year-1
 for q in range(1,5):
  qs=pd.Timestamp(f'{cy}-{(q-1)*3+1:02d}-01',tz='UTC')
  qe=qs+pd.DateOffset(months=3)
  trq=r[r.event_start<qs-pd.Timedelta(days=30)].copy()
  cq=r[(r.event_start>=qs)&(r.event_start<qe)].copy()
  if trq.y.nunique()<2 or cq.empty: continue
  mq=fit(trq); cq['p_oof']=mq.predict_proba(cq[num+cat])[:,1]
  parts.append(cq)
 cal=pd.concat(parts,ignore_index=True)
 start=pd.Timestamp(f'{year}-01-01',tz='UTC')
 end=pd.Timestamp(f'{year+1}-01-01',tz='UTC')
 train=r[r.event_start<start-pd.Timedelta(days=30)].copy()
 test=r[(r.event_start>=start)&(r.event_start<end)].copy()
 test=test[test.event_start+pd.Timedelta(days=30)<=r.obs_time.max()+pd.Timedelta(days=1)].copy()
 m=fit(train); test['raw']=m.predict_proba(test[num+cat])[:,1]
 sources={'pooled':cal,'H2_only':cal[cal.cohort=='H2'],
          'control_only':cal[cal.cohort=='control']}
 for source,c in sources.items():
  glob,off=get_offsets(c)
  for target in ['pooled','H2','control']:
   t=test if target=='pooled' else test[test.cohort==target]
   if t.y.nunique()<2 or t.ek.nunique()<5: continue
   preds={'raw':t.raw.to_numpy(),
    'global':expit(logit(np.clip(t.raw.to_numpy(),1e-6,1-1e-6))+glob),
    'distance_3band_k20':calibrate(t,glob,off,20)}
   for method,pp in preds.items():
    metrics.append({'year':year,'calibration_source':source,'test_cohort':target,
     'method':method,'events':t.ek.nunique(),'rows':len(t),
     'positive_events':int(t.groupby('ek').y.max().sum()),
     'auc':roc_auc_score(t.y,pp),'brier':brier_score_loss(t.y,pp),
     'logloss':log_loss(t.y,pp,labels=[0,1]),
     'observed':t.y.mean(),'predicted':pp.mean()})
    z=t.copy(); z['p']=pp; z['band']=band(z.dist)
    for b,g in z.groupby('band',observed=True):
     band_rows.append({'year':year,'calibration_source':source,
      'test_cohort':target,'method':method,'band':str(b),'rows':len(g),
      'events':g.ek.nunique(),'positive_events':int(g.groupby('ek').y.max().sum()),
      'observed':g.y.mean(),'predicted':g.p.mean()})
    if method=='distance_3band_k20':
     t0=t.reset_index(drop=True)
     groups=[g.index.to_numpy() for _,g in t0.groupby('ek')]
     rng=np.random.default_rng(20000+year+len(source)+len(target))
     db=[]; dl=[]
     for _ in range(100):
      chosen=rng.integers(0,len(groups),len(groups))
      ix=np.concatenate([groups[j] for j in chosen]); yy=t0.y.to_numpy()[ix]
      db.append(brier_score_loss(yy,pp[ix])-brier_score_loss(yy,t0.raw.to_numpy()[ix]))
      dl.append(log_loss(yy,pp[ix],labels=[0,1])-
                log_loss(yy,t0.raw.to_numpy()[ix],labels=[0,1]))
     boot_rows.append({'year':year,'calibration_source':source,
      'test_cohort':target,'delta_brier':np.mean(db),
      'brier_low':np.quantile(db,.025),'brier_high':np.quantile(db,.975),
      'delta_logloss':np.mean(dl),'logloss_low':np.quantile(dl,.025),
      'logloss_high':np.quantile(dl,.975)})
pd.DataFrame(metrics).to_csv('cohort_transfer20_metrics.csv',index=False)
pd.DataFrame(band_rows).to_csv('cohort_transfer20_bands.csv',index=False)
pd.DataFrame(boot_rows).to_csv('cohort_transfer20_bootstrap.csv',index=False)
print(pd.DataFrame(metrics).to_string(index=False))
print(pd.DataFrame(boot_rows).to_string(index=False))
