#!/usr/bin/env python3
"""Round 13: distance x ATR response surface with event-cluster uncertainty.

Inputs:
  --price-bars: 1m trade OHLC CSV with timestamp_ms/trade_high/trade_low/trade_close
  --event-panel: round-09 daily at-risk panel with cohort,event_id,timestamp,
                 direction,day,dist,atrp,dist_atr,y
All event rows are dependent; bootstrap whole event clusters.
"""
import argparse
import numpy as np
import pandas as pd
from sklearn.compose import ColumnTransformer
from sklearn.preprocessing import OneHotEncoder, StandardScaler, SplineTransformer
from sklearn.pipeline import make_pipeline
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import roc_auc_score, brier_score_loss, log_loss

p=argparse.ArgumentParser()
p.add_argument('--price-bars',required=True)
p.add_argument('--event-panel',required=True)
p.add_argument('--output-prefix',default='response_surface13')
a=p.parse_args()

raw=pd.read_csv(a.price_bars,usecols=['timestamp_ms','trade_high','trade_low','trade_close'])
raw['ts']=pd.to_datetime(raw.timestamp_ms,unit='ms',utc=True);raw=raw.set_index('ts')
daily=raw.resample('1D',label='left',closed='left').agg(
    {'trade_high':'max','trade_low':'min','trade_close':'last'}).dropna()
ema=daily.trade_close.ewm(span=200,adjust=False,min_periods=200).mean()
slope=ema/ema.shift(30)-1
regime=pd.Series(np.select([
    (daily.trade_close>ema)&(slope>0),
    (daily.trade_close<ema)&(slope<0)],['bull','bear'],default='transition'),
    index=daily.index).shift(1)

r=pd.read_csv(a.event_panel,parse_dates=['timestamp'])
r['event_start']=pd.to_datetime(r.timestamp,utc=True)
r['obs_time']=r.event_start+pd.to_timedelta(r.day,unit='D')
r['regime']=regime.reindex(r.obs_time.dt.floor('D')).to_numpy()
r=r.replace([np.inf,-np.inf],np.nan).dropna(
    subset=['dist','atrp','dist_atr','day','y','regime']).copy()
r['event_key']=r.cohort.astype(str)+'|'+r.event_id.astype(str)
r['dist_pct']=100*r.dist;r['atr_pct']=100*r.atrp
print('PANEL',len(r),'events',r.event_key.nunique(),
      'positive_rows',int(r.y.sum()),
      'positive_events',int(r.groupby('event_key').y.max().sum()))

# Descriptive quantile response surface. Quantile cuts are not predictive thresholds.
for name,col in [('distance','dist'),('volatility','atrp')]:
    cuts=np.unique(r[col].quantile([0,.25,.5,.75,1]).to_numpy())
    r[name+'_bin']=pd.cut(r[col],bins=cuts,include_lowest=True,duplicates='drop')
    print(name,'edges',cuts)

rng=np.random.default_rng(20261224)
cells=[]
for cohort in ['ALL','H2','control']:
    z=r if cohort=='ALL' else r[r.cohort==cohort]
    for (db,vb),g in z.groupby(['distance_bin','volatility_bin'],observed=True):
        ev=g.groupby('event_key').y.agg(['size','sum'])
        n=ev['size'].to_numpy(float); y=ev['sum'].to_numpy(float)
        draws=rng.integers(0,len(ev),size=(1000,len(ev)))
        boot=y[draws].sum(1)/n[draws].sum(1)
        positive_events=int((y>0).sum())
        cells.append({'cohort':cohort,'distance_bin':str(db),'volatility_bin':str(vb),
          'risk_rows':len(g),'events':len(ev),'positive_rows':int(g.y.sum()),
          'positive_events':positive_events,'risk_rate':g.y.mean(),
          'cluster_ci_low':np.quantile(boot,.025),'cluster_ci_high':np.quantile(boot,.975),
          'support_flag':'LOW' if len(ev)<8 or positive_events<3 else 'OK'})
pd.DataFrame(cells).to_csv(a.output_prefix+'_cells.csv',index=False)

# Fixed percentage bands make the result easier to interpret.
r['dist_fixed']=pd.cut(r.dist_pct,[0,2,5,10,20,100],right=False,include_lowest=True)
r['atr_fixed']=pd.cut(r.atr_pct,[0,.75,1,1.25,1.5,2,3,5,100],right=False,include_lowest=True)
fixed=[]
for (db,vb),g in r.groupby(['dist_fixed','atr_fixed'],observed=True):
    fixed.append({'distance_pct_bin':str(db),'atr_pct_bin':str(vb),
      'risk_rows':len(g),'events':g.event_key.nunique(),
      'positive_events':int(g.groupby('event_key').y.max().sum()),'risk_rate':g.y.mean()})
pd.DataFrame(fixed).to_csv(a.output_prefix+'_fixed_bins.csv',index=False)

# Same fixed bins, split by cohort, with event-cluster bootstrap CIs.
r['dist_fixed_ci']=r.dist_fixed;r['atr_fixed_ci']=r.atr_fixed
fixed_ci=[]
for cohort in ['ALL','H2','control']:
    z=r if cohort=='ALL' else r[r.cohort==cohort]
    for (db,vb),g in z.groupby(['dist_fixed_ci','atr_fixed_ci'],observed=True):
        ev=g.groupby('event_key').y.agg(['size','sum'])
        n=ev['size'].to_numpy(float); y=ev['sum'].to_numpy(float)
        draws=rng.integers(0,len(ev),size=(1000,len(ev)))
        boot=y[draws].sum(1)/n[draws].sum(1)
        fixed_ci.append({'cohort':cohort,'distance_pct_bin':str(db),'atr_pct_bin':str(vb),
          'risk_rows':len(g),'events':len(ev),'positive_events':int((y>0).sum()),
          'risk_rate':g.y.mean(),'cluster_ci_low':np.quantile(boot,.025),
          'cluster_ci_high':np.quantile(boot,.975)})
pd.DataFrame(fixed_ci).to_csv(a.output_prefix+'_fixed_bins_cluster_ci.csv',index=False)

# Strict chronological OOT folds; regime is lagged and transforms are train-fit.
folds=[('2025-07-01','2025-09-29'),('2026-01-01','2026-03-31'),
       ('2026-07-01','2026-09-29')]
cat=['direction','cohort','regime']
models={
 'base_dist_age_controls':['dist','day'],
 'plus_atrp_main_effect':['dist','atrp','day'],
 'dist_atrp_interaction':['dist','atrp','dist_x_atrp','day'],
 'spline_dist_atrp_interaction':[
   *[f'dist_s{i}' for i in range(1,5)],
   *[f'atrp_s{i}' for i in range(1,5)],'dist_x_atrp','day']}
metrics=[]
for start,end in folds:
    s=pd.Timestamp(start,tz='UTC');e=pd.Timestamp(end,tz='UTC')
    train=r[r.event_start<s-pd.Timedelta(days=30)].copy()
    test=r[(r.event_start>=s)&(r.event_start<e)].copy()
    test=test[test.event_start+pd.Timedelta(days=30)<=r.obs_time.max()+pd.Timedelta(days=1)].copy()
    if train.y.nunique()<2 or test.y.nunique()<2: continue
    mu_d,sd_d=train.dist.mean(),train.dist.std()
    mu_v,sd_v=train.atrp.mean(),train.atrp.std()
    for frame in [train,test]:
        frame['dist_z']=(frame.dist-mu_d)/sd_d
        frame['atrp_z']=(frame.atrp-mu_v)/sd_v
        frame['dist_x_atrp']=frame.dist_z*frame.atrp_z
    spld=SplineTransformer(n_knots=4,degree=2,include_bias=False).fit(train[['dist']])
    splv=SplineTransformer(n_knots=4,degree=2,include_bias=False).fit(train[['atrp']])
    for frame in [train,test]:
        xd=spld.transform(frame[['dist']]);xv=splv.transform(frame[['atrp']])
        for j in range(xd.shape[1]): frame[f'dist_s{j+1}']=xd[:,j]
        for j in range(xv.shape[1]): frame[f'atrp_s{j+1}']=xv[:,j]
    print('FOLD',start,'train_events',train.event_key.nunique(),
          'test_events',test.event_key.nunique(),'test_rows',len(test))
    for name,nums in models.items():
        prep=ColumnTransformer([
          ('num',StandardScaler(),nums),
          ('cat',OneHotEncoder(handle_unknown='ignore'),cat)])
        model=make_pipeline(prep,LogisticRegression(C=.1,max_iter=4000))
        model.fit(train[nums+cat],train.y)
        pred=model.predict_proba(test[nums+cat])[:,1]
        row={'fold':start,'model':name,'train_events':train.event_key.nunique(),
          'test_events':test.event_key.nunique(),'test_rows':len(test),
          'positive_events':int(test.groupby('event_key').y.max().sum()),
          'auc':roc_auc_score(test.y,pred),'brier':brier_score_loss(test.y,pred),
          'logloss':log_loss(test.y,pred,labels=[0,1]),
          'observed':test.y.mean(),'pred_mean':pred.mean()}
        metrics.append(row);print(row)
met=pd.DataFrame(metrics);met.to_csv(a.output_prefix+'_oot_metrics.csv',index=False)
print('MACRO OOT')
print(met.groupby('model')[['auc','brier','logloss']].mean().to_string())
print('Do not pool fold-specific predictions into one headline AUC.')
print('Structural-risk research only; not a directional forecast or trading signal.')
