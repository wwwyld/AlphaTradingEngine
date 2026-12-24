#!/usr/bin/env python3
"""Round 19: sensitivity to distance-bin count and shrinkage strength."""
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
def make_band(x,kind):
 if kind=='2band':
  edges=[0,.02,1]; labels=['near','far']
 elif kind=='3band':
  edges=[0,.02,.05,1]; labels=['near','mid','far']
 else:
  edges=[0,.02,.05,.1,.2,1]; labels=['0-2','2-5','5-10','10-20','20+']
 return pd.cut(x,edges,labels=labels,right=False,include_lowest=True)
rows=[]; bands=[]; boots=[]
for year in [2025,2026]:
 cal_year=year-1; parts=[]
 for q in range(1,5):
  qs=pd.Timestamp(f'{cal_year}-{(q-1)*3+1:02d}-01',tz='UTC')
  qe=qs+pd.DateOffset(months=3)
  trq=r[r.event_start<qs-pd.Timedelta(days=30)].copy()
  cq=r[(r.event_start>=qs)&(r.event_start<qe)].copy()
  if trq.y.nunique()<2 or len(cq)==0: continue
  mq=fit(trq)
  cq['p_oof']=mq.predict_proba(cq[num+cat])[:,1]
  parts.append(cq)
 cal=pd.concat(parts,ignore_index=True)
 start=pd.Timestamp(f'{year}-01-01',tz='UTC')
 end=pd.Timestamp(f'{year+1}-01-01',tz='UTC')
 train=r[r.event_start<start-pd.Timedelta(days=30)].copy()
 test=r[(r.event_start>=start)&(r.event_start<end)].copy()
 test=test[test.event_start+pd.Timedelta(days=30)<=r.obs_time.max()+pd.Timedelta(days=1)].copy()
 m=fit(train)
 test['raw']=m.predict_proba(test[num+cat])[:,1]
 rawp=test.raw.to_numpy()
 global_shift=logit(np.clip(cal.y.mean(),1e-6,1-1e-6))-logit(
  np.clip(cal.p_oof.mean(),1e-6,1-1e-6))
 for kind in ['2band','3band','5band']:
  cb=cal.copy(); tb=test.copy()
  cb['band']=make_band(cb.dist,kind); tb['band']=make_band(tb.dist,kind)
  offsets={}
  for b,g in cb.groupby('band',observed=True):
   delta=logit(np.clip(g.y.mean(),1e-6,1-1e-6))-logit(
    np.clip(g.p_oof.mean(),1e-6,1-1e-6))
   offsets[str(b)]={'delta':delta,'events':g.ek.nunique()}
  for k in [10,20,40]:
   pp=[]
   for _,z in tb.iterrows():
    info=offsets.get(str(z.band))
    delta=global_shift if info is None else global_shift+(
     info['events']/(info['events']+k))*(info['delta']-global_shift)
    pp.append(expit(logit(np.clip(z.raw,1e-6,1-1e-6))+delta))
   pp=np.asarray(pp); name=f'{kind}_k{k}'
   rows.append({'year':year,'model':name,'test_events':test.ek.nunique(),
    'rows':len(test),'auc':roc_auc_score(test.y,pp),
    'brier':brier_score_loss(test.y,pp),
    'logloss':log_loss(test.y,pp,labels=[0,1]),
    'observed':test.y.mean(),'predicted':pp.mean()})
   z=test.copy(); z['p']=pp; z['band']=tb.band
   for b,g in z.groupby('band',observed=True):
    bands.append({'year':year,'model':name,'band':str(b),'rows':len(g),
     'events':g.ek.nunique(),'positive_events':g.groupby('ek').y.max().sum(),
     'observed':g.y.mean(),'predicted':g.p.mean()})
   rng=np.random.default_rng(19000+year+k+len(kind))
   t0=test.reset_index(drop=True)
   groups=[g.index.to_numpy() for _,g in t0.groupby('ek')]
   db=[]; dl=[]
   for _ in range(300):
    chosen=rng.integers(0,len(groups),len(groups))
    ix=np.concatenate([groups[j] for j in chosen])
    yy=t0.y.to_numpy()[ix]
    db.append(brier_score_loss(yy,pp[ix])-brier_score_loss(yy,rawp[ix]))
    dl.append(log_loss(yy,pp[ix],labels=[0,1])-
              log_loss(yy,rawp[ix],labels=[0,1]))
   boots.append({'year':year,'model':name,'delta_brier':np.mean(db),
    'brier_low':np.quantile(db,.025),'brier_high':np.quantile(db,.975),
    'delta_logloss':np.mean(dl),'logloss_low':np.quantile(dl,.025),
    'logloss_high':np.quantile(dl,.975)})
 for name,pp in [('raw',rawp),('global_intercept',
   expit(logit(np.clip(rawp,1e-6,1-1e-6))+global_shift))]:
  rows.append({'year':year,'model':name,'test_events':test.ek.nunique(),
   'rows':len(test),'auc':roc_auc_score(test.y,pp),
   'brier':brier_score_loss(test.y,pp),
   'logloss':log_loss(test.y,pp,labels=[0,1]),
   'observed':test.y.mean(),'predicted':pp.mean()})
pd.DataFrame(rows).to_csv('calibration_sensitivity19_metrics.csv',index=False)
pd.DataFrame(bands).to_csv('calibration_sensitivity19_bands.csv',index=False)
pd.DataFrame(boots).to_csv('calibration_sensitivity19_bootstrap.csv',index=False)
print(pd.DataFrame(rows).to_string(index=False))
print(pd.DataFrame(boots).to_string(index=False))
