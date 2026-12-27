#!/usr/bin/env python3
"""Round 16A: forward-year calibration diagnostics for continuous distance."""
import pandas as pd, numpy as np
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder, StandardScaler
from sklearn.pipeline import make_pipeline
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import roc_auc_score, brier_score_loss, log_loss
from scipy.special import logit

P='G40_price_bars_1m.csv'
E='control_sample09_panel.csv'
raw=pd.read_csv(P,usecols=['timestamp_ms','trade_high','trade_low','trade_close'])
raw['ts']=pd.to_datetime(raw.timestamp_ms,unit='ms',utc=True);raw=raw.set_index('ts')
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
r=r.dropna(subset=['regime','dist','day','y']).copy()
r['event_key']=r.cohort+'|'+r.event_id
num=['dist','day'];cat=['direction','cohort','regime'];rows=[]
for year in [2025,2026]:
    start=pd.Timestamp(f'{year}-01-01',tz='UTC')
    end=pd.Timestamp(f'{year+1}-01-01',tz='UTC')
    train=r[r.event_start<start-pd.Timedelta(days=30)].copy()
    test=r[(r.event_start>=start)&(r.event_start<end)].copy()
    test=test[test.event_start+pd.Timedelta(days=30)<=r.obs_time.max()+pd.Timedelta(days=1)].copy()
    prep=ColumnTransformer([('num',StandardScaler(),num),
      ('cat',OneHotEncoder(handle_unknown='ignore'),cat)])
    model=make_pipeline(prep,LogisticRegression(C=.1,max_iter=4000))
    model.fit(train[num+cat],train.y);pred=model.predict_proba(test[num+cat])[:,1]
    lp=logit(np.clip(pred,1e-6,1-1e-6)).reshape(-1,1)
    cal=LogisticRegression(C=1e6,max_iter=2000).fit(lp,test.y)
    row={'year':year,'train_events':train.event_key.nunique(),
      'test_events':test.event_key.nunique(),'test_rows':len(test),
      'positive_events':int(test.groupby('event_key').y.max().sum()),
      'auc':roc_auc_score(test.y,pred),'brier':brier_score_loss(test.y,pred),
      'logloss':log_loss(test.y,pred,labels=[0,1]),
      'observed_rate':test.y.mean(),'pred_mean':pred.mean(),
      'calibration_intercept':float(cal.intercept_[0]),
      'calibration_slope':float(cal.coef_[0,0])}
    rows.append(row);print(row)
    test=test.copy();test['pred']=pred
    test['distance_band']=pd.cut(test.dist,[0,.02,.05,.1,.2,1],
      labels=['0-2','2-5','5-10','10-20','20+'],right=False,include_lowest=True)
    print(test.groupby('distance_band',observed=True).agg(
      rows=('y','size'),events=('event_key','nunique'),
      observed=('y','mean'),predicted=('pred','mean')).to_string())
pd.DataFrame(rows).to_csv('temporal_calibration16_metrics.csv',index=False)
