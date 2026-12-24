#!/usr/bin/env python3
"""Round 16B: compare continuous, fixed-band, and spline distance OOT."""
import pandas as pd, numpy as np
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder, StandardScaler, SplineTransformer
from sklearn.pipeline import make_pipeline
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import roc_auc_score, brier_score_loss, log_loss

raw=pd.read_csv('G40_price_bars_1m.csv',
  usecols=['timestamp_ms','trade_high','trade_low','trade_close'])
raw['ts']=pd.to_datetime(raw.timestamp_ms,unit='ms',utc=True);raw=raw.set_index('ts')
d=raw.resample('1D',label='left',closed='left').agg(
  {'trade_high':'max','trade_low':'min','trade_close':'last'}).dropna()
ema=d.trade_close.ewm(span=200,adjust=False,min_periods=200).mean()
slope=ema/ema.shift(30)-1
reg=pd.Series(np.select([(d.trade_close>ema)&(slope>0),
  (d.trade_close<ema)&(slope<0)],['bull','bear'],default='transition'),
  index=d.index).shift(1)
r=pd.read_csv('control_sample09_panel.csv',parse_dates=['timestamp'])
r['event_start']=pd.to_datetime(r.timestamp,utc=True)
r['obs_time']=r.event_start+pd.to_timedelta(r.day,unit='D')
r['regime']=reg.reindex(r.obs_time.dt.floor('D')).to_numpy()
r=r.dropna(subset=['regime']).copy()
r['dist_band']=pd.cut(r.dist,[0,.02,.05,.1,.2,1],
  labels=['0-2','2-5','5-10','10-20','20+'],right=False,include_lowest=True)
cat0=['direction','cohort','regime'];rows=[]
for year in [2025,2026]:
  start=pd.Timestamp(f'{year}-01-01',tz='UTC')
  end=pd.Timestamp(f'{year+1}-01-01',tz='UTC')
  tr=r[r.event_start<start-pd.Timedelta(days=30)].copy()
  te=r[(r.event_start>=start)&(r.event_start<end)].copy()
  te=te[te.event_start+pd.Timedelta(days=30)<=r.obs_time.max()+pd.Timedelta(days=1)].copy()
  spline=SplineTransformer(n_knots=4,degree=2,include_bias=False).fit(tr[['dist']])
  for x in [tr,te]:
    arr=spline.transform(x[['dist']])
    for j in range(arr.shape[1]): x[f's{j+1}']=arr[:,j]
  models={
    'continuous_distance':(['dist','day'],cat0),
    'fixed_distance_bands':(['day'],cat0+['dist_band']),
    'spline_distance':(['day']+[f's{i}' for i in range(1,arr.shape[1]+1)],cat0)}
  for name,(nums,cats) in models.items():
    prep=ColumnTransformer([('num',StandardScaler(),nums),
      ('cat',OneHotEncoder(handle_unknown='ignore'),cats)])
    model=make_pipeline(prep,LogisticRegression(C=.1,max_iter=4000))
    model.fit(tr[nums+cats],tr.y);pred=model.predict_proba(te[nums+cats])[:,1]
    rows.append({'year':year,'model':name,'train_events':tr.event_id.nunique(),
      'test_events':te.event_id.nunique(),'test_rows':len(te),
      'auc':roc_auc_score(te.y,pred),'brier':brier_score_loss(te.y,pred),
      'logloss':log_loss(te.y,pred,labels=[0,1]),
      'observed_mean':te.y.mean(),'predicted_mean':pred.mean()})
    z=te.copy();z['pred']=pred
    z['band']=pd.cut(z.dist,[0,.02,.05,.1,.2,1],
      labels=['0-2','2-5','5-10','10-20','20+'],right=False,include_lowest=True)
    print(year,name,rows[-1])
    print(z.groupby('band',observed=True).agg(
      rows=('y','size'),events=('event_id','nunique'),
      observed=('y','mean'),predicted=('pred','mean')).to_string())
out=pd.DataFrame(rows);out.to_csv('temporal_calibration16_models.csv',index=False)
print(out.to_string(index=False))
