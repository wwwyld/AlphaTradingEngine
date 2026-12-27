#!/usr/bin/env python3
"""Round 18: forward-year distance-conditional hazard calibration."""
import pandas as pd, numpy as np
from scipy.special import expit, logit
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder, StandardScaler
from sklearn.pipeline import make_pipeline
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import roc_auc_score,brier_score_loss,log_loss

P='G40_price_bars_1m.csv'
E='control_sample09_panel.csv'
raw=pd.read_csv(P,usecols=['timestamp_ms','trade_high','trade_low','trade_close'])
raw['ts']=pd.to_datetime(raw.timestamp_ms,unit='ms',utc=True)
raw=raw.set_index('ts')
d=raw.resample('1D',label='left',closed='left').agg(
 {'trade_high':'max','trade_low':'min','trade_close':'last'}).dropna()
ema=d.trade_close.ewm(span=200,adjust=False,min_periods=200).mean()
slope=ema/ema.shift(30)-1
reg=pd.Series(np.select([(d.trade_close>ema)&(slope>0),
 (d.trade_close<ema)&(slope<0)],['bull','bear'],default='transition'),
 index=d.index).shift(1)
r=pd.read_csv(E,parse_dates=['timestamp'])
r['event_start']=pd.to_datetime(r.timestamp,utc=True)
r['obs_time']=r.event_start+pd.to_timedelta(r.day,unit='D')
r['regime']=reg.reindex(r.obs_time.dt.floor('D')).to_numpy()
r=r.dropna(subset=['regime']).copy()
r['ek']=r.cohort.astype(str)+'|'+r.event_id.astype(str)
num=['dist','day']; cat=['direction','cohort','regime']
def fit(t):
 prep=ColumnTransformer([('n',StandardScaler(),num),
  ('c',OneHotEncoder(handle_unknown='ignore'),cat)])
 m=make_pipeline(prep,LogisticRegression(C=.1,max_iter=4000))
 m.fit(t[num+cat],t.y)
 return m
rows=[]; bandrows=[]; bootrows=[]
for ty in [2025,2026]:
 cy=ty-1; parts=[]
 for q in range(1,5):
  qs=pd.Timestamp(f'{cy}-{(q-1)*3+1:02d}-01',tz='UTC')
  qe=qs+pd.DateOffset(months=3)
  trq=r[r.event_start<qs-pd.Timedelta(days=30)].copy()
  cq=r[(r.event_start>=qs)&(r.event_start<qe)].copy()
  if len(trq)==0 or trq.y.nunique()<2 or len(cq)==0: continue
  mq=fit(trq); cq['p_oof']=mq.predict_proba(cq[num+cat])[:,1]
  parts.append(cq)
 cal=pd.concat(parts,ignore_index=True)
 start=pd.Timestamp(f'{ty}-01-01',tz='UTC')
 end=pd.Timestamp(f'{ty+1}-01-01',tz='UTC')
 train=r[r.event_start<start-pd.Timedelta(days=30)].copy()
 test=r[(r.event_start>=start)&(r.event_start<end)].copy()
 test=test[test.event_start+pd.Timedelta(days=30)<=r.obs_time.max()+pd.Timedelta(days=1)].copy()
 m=fit(train); test['raw']=m.predict_proba(test[num+cat])[:,1]
 test['band']=pd.cut(test.dist,[0,.02,.05,.1,.2,1],
  labels=['0-2','2-5','5-10','10-20','20+'],right=False,include_lowest=True)
 cal['band']=pd.cut(cal.dist,[0,.02,.05,.1,.2,1],
  labels=['0-2','2-5','5-10','10-20','20+'],right=False,include_lowest=True)
 global_shift=logit(np.clip(cal.y.mean(),1e-6,1-1e-6))-logit(
  np.clip(cal.p_oof.mean(),1e-6,1-1e-6))
 offsets={}
 for b,g in cal.groupby('band',observed=True):
  delta=logit(np.clip(g.y.mean(),1e-6,1-1e-6))-logit(
   np.clip(g.p_oof.mean(),1e-6,1-1e-6))
  offsets[str(b)]={'delta':delta,'events':g.ek.nunique()}
 preds={'raw':test.raw.to_numpy(),
  'global_intercept':expit(logit(np.clip(test.raw,1e-6,1-1e-6))+global_shift)}
 for k in [10,20,40]:
  pp=[]
  for _,row in test.iterrows():
   info=offsets.get(str(row.band))
   delta=global_shift if info is None else global_shift+(
    info['events']/(info['events']+k))*(info['delta']-global_shift)
   pp.append(expit(logit(np.clip(row.raw,1e-6,1-1e-6))+delta))
  preds[f'distance_shrink_k{k}']=np.array(pp)
 for name,p in preds.items():
  rows.append({'year':ty,'model':name,'test_events':test.ek.nunique(),
   'rows':len(test),'auc':roc_auc_score(test.y,p),
   'brier':brier_score_loss(test.y,p),
   'logloss':log_loss(test.y,p,labels=[0,1]),
   'observed':test.y.mean(),'predicted':p.mean()})
  z=test.copy(); z['p']=p
  for b,g in z.groupby('band',observed=True):
   bandrows.append({'year':ty,'model':name,'band':str(b),'rows':len(g),
    'events':g.ek.nunique(),'observed':g.y.mean(),'predicted':g.p.mean()})
 rng=np.random.default_rng(1800+ty)
 te0=test.reset_index(drop=True)
 groups=[g.index.to_numpy() for _,g in te0.groupby('ek')]
 for name in ['distance_shrink_k10','distance_shrink_k20','distance_shrink_k40']:
  db=[]; dl=[]
  for _ in range(500):
   chosen=rng.integers(0,len(groups),size=len(groups))
   ix=np.concatenate([groups[j] for j in chosen])
   yy=te0.y.to_numpy()[ix]
   db.append(brier_score_loss(yy,preds[name][ix])-brier_score_loss(yy,preds['raw'][ix]))
   dl.append(log_loss(yy,preds[name][ix],labels=[0,1])-
             log_loss(yy,preds['raw'][ix],labels=[0,1]))
  bootrows.append({'year':ty,'model':name,'delta_brier_mean':np.mean(db),
   'delta_brier_low':np.quantile(db,.025),'delta_brier_high':np.quantile(db,.975),
   'delta_logloss_mean':np.mean(dl),'delta_logloss_low':np.quantile(dl,.025),
   'delta_logloss_high':np.quantile(dl,.975)})
pd.DataFrame(rows).to_csv('distance_calibration18_metrics.csv',index=False)
pd.DataFrame(bandrows).to_csv('distance_calibration18_bands.csv',index=False)
pd.DataFrame(bootrows).to_csv('distance_calibration18_bootstrap.csv',index=False)
print(pd.DataFrame(rows).to_string(index=False))
print(pd.DataFrame(bootrows).to_string(index=False))
