#!/usr/bin/env python3
"""Round 14: test distance-risk stability by regime, direction and event age."""
import pandas as pd, numpy as np
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder, StandardScaler
from sklearn.pipeline import make_pipeline
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import roc_auc_score, brier_score_loss, log_loss

P='G40_price_bars_1m.csv'
E='control_sample09_panel.csv'
raw=pd.read_csv(P,usecols=['timestamp_ms','trade_high','trade_low','trade_close'])
raw['ts']=pd.to_datetime(raw.timestamp_ms,unit='ms',utc=True);raw=raw.set_index('ts')
d=raw.resample('1D',label='left',closed='left').agg(
    {'trade_high':'max','trade_low':'min','trade_close':'last'}).dropna()
ema=d.trade_close.ewm(span=200,adjust=False,min_periods=200).mean()
slope=ema/ema.shift(30)-1
reg=pd.Series(np.select([
    (d.trade_close>ema)&(slope>0),(d.trade_close<ema)&(slope<0)],
    ['bull','bear'],default='transition'),index=d.index).shift(1)
r=pd.read_csv(E,parse_dates=['timestamp'])
r['event_start']=pd.to_datetime(r.timestamp,utc=True)
r['obs_time']=r.event_start+pd.to_timedelta(r.day,unit='D')
r['regime']=reg.reindex(r.obs_time.dt.floor('D')).to_numpy()
r=r.dropna(subset=['regime','dist','day','y']).copy()
r['ek']=r.cohort+'|'+r.event_id
r['dist_bin']=pd.cut(r.dist*100,[0,2,5,10,20,100],right=False,include_lowest=True)
r['age_bin']=pd.cut(r.day,[0,7,14,29],labels=['1-7d','8-14d','15-29d'],right=True)
r['direction_label']=r.direction.map({1:'up-momentum',-1:'down-momentum'})
rng=np.random.default_rng(140024)

# Stratified rates and event-cluster bootstrap confidence intervals.
rows=[]
for factor in ['regime','direction_label','age_bin']:
    for level,g0 in r.groupby(factor,observed=True):
        for db,g in g0.groupby('dist_bin',observed=True):
            ev=g.groupby('ek').y.agg(['size','sum'])
            n=ev['size'].to_numpy(float); y=ev['sum'].to_numpy(float); N=len(ev)
            draws=rng.integers(0,N,(1000,N))
            boot=y[draws].sum(1)/n[draws].sum(1)
            rows.append({'factor':factor,'level':str(level),'distance':str(db),
              'rows':len(g),'events':N,'positive_events':int((y>0).sum()),
              'rate':g.y.mean(),'ci_low':np.quantile(boot,.025),
              'ci_high':np.quantile(boot,.975),
              'support':'LOW' if N<10 or (y>0).sum()<3 else 'OK'})
pd.DataFrame(rows).to_csv('stratified_distance14_cells.csv',index=False)

# Chronological OOT interaction comparison with 30-day event-start purge.
folds=[('2025-07-01','2025-09-29'),('2026-01-01','2026-03-31'),
       ('2026-07-01','2026-09-29')]
models=['baseline','distance_x_direction','distance_x_regime',
        'distance_x_age','all_interactions']
metrics=[]
for start,end in folds:
    s=pd.Timestamp(start,tz='UTC');e=pd.Timestamp(end,tz='UTC')
    tr=r[r.event_start<s-pd.Timedelta(days=30)].copy()
    te=r[(r.event_start>=s)&(r.event_start<e)].copy()
    te=te[te.event_start+pd.Timedelta(days=30)<=r.obs_time.max()+pd.Timedelta(days=1)].copy()
    if tr.y.nunique()<2 or te.y.nunique()<2: continue
    mu,sd=tr.dist.mean(),tr.dist.std()
    for x in [tr,te]:
        x['dz']=(x.dist-mu)/sd
        x['dxdir']=x.dz*x.direction
        x['dx_bull']=x.dz*(x.regime=='bull').astype(int)
        x['dx_bear']=x.dz*(x.regime=='bear').astype(int)
        x['dx_age2']=x.dz*(x.age_bin=='8-14d').astype(int)
        x['dx_age3']=x.dz*(x.age_bin=='15-29d').astype(int)
    specs={
      'baseline':['dist','day'],
      'distance_x_direction':['dist','day','dxdir'],
      'distance_x_regime':['dist','day','dx_bull','dx_bear'],
      'distance_x_age':['dist','day','dx_age2','dx_age3'],
      'all_interactions':['dist','day','dxdir','dx_bull','dx_bear','dx_age2','dx_age3']}
    cats=['direction','cohort','regime']
    for name in models:
        nums=specs[name]
        prep=ColumnTransformer([
          ('num',StandardScaler(),nums),
          ('cat',OneHotEncoder(handle_unknown='ignore'),cats)])
        m=make_pipeline(prep,LogisticRegression(C=.1,max_iter=4000))
        m.fit(tr[nums+cats],tr.y);pred=m.predict_proba(te[nums+cats])[:,1]
        metrics.append({'fold':start,'model':name,'train_events':tr.ek.nunique(),
          'test_events':te.ek.nunique(),'test_rows':len(te),
          'positive_events':int(te.groupby('ek').y.max().sum()),
          'auc':roc_auc_score(te.y,pred),'brier':brier_score_loss(te.y,pred),
          'logloss':log_loss(te.y,pred,labels=[0,1])})
met=pd.DataFrame(metrics);met.to_csv('stratified_distance14_oot.csv',index=False)
print('PANEL',len(r),'events',r.ek.nunique(),
      'positive events',int(r.groupby('ek').y.max().sum()))
print(met.groupby('model')[['auc','brier','logloss']].mean().to_string())
print('Cluster bootstrap is used for strata; no direction forecast or trading signal.')
