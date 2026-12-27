#!/usr/bin/env python3
"""Round 15: calendar-year and H2/control stability of distance risk."""
import pandas as pd
import numpy as np

PANEL='control_sample09_panel.csv'
r=pd.read_csv(PANEL,parse_dates=['timestamp'])
r['event_start']=pd.to_datetime(r.timestamp,utc=True)
r['event_year']=r.event_start.dt.year
r['event_key']=r.cohort.astype(str)+'|'+r.event_id.astype(str)
r['distance_bin']=pd.cut(r.dist*100,[0,2,5,10,20,100],
                         right=False,include_lowest=True)
rng=np.random.default_rng(150024)
rows=[]
for year in sorted(r.event_year.unique()):
    for cohort in ['ALL','H2','control']:
        z=r[r.event_year==year] if cohort=='ALL' else r[
            (r.event_year==year)&(r.cohort==cohort)]
        for band,g in z.groupby('distance_bin',observed=True):
            ev=g.groupby('event_key').y.agg(['size','sum'])
            if len(ev)==0: continue
            n=ev['size'].to_numpy(float)
            y=ev['sum'].to_numpy(float)
            draws=rng.integers(0,len(ev),(3000,len(ev)))
            boot=y[draws].sum(1)/n[draws].sum(1)
            rows.append({
                'event_year':year,'cohort':cohort,'distance':str(band),
                'rows':len(g),'events':len(ev),
                'positive_events':int((y>0).sum()),
                'risk_rate':g.y.mean(),
                'cluster_ci_low':np.quantile(boot,.025),
                'cluster_ci_high':np.quantile(boot,.975)})
out=pd.DataFrame(rows)
out.to_csv('calendar_cohort15.csv',index=False)
print('EVENT-YEAR / COHORT COUNTS')
print(r.groupby(['event_year','cohort']).agg(
    rows=('y','size'),events=('event_key','nunique'),
    positive_rows=('y','sum')).to_string())
for year in sorted(r.event_year.unique()):
    print('\nYEAR',year,'ALL')
    print(out[(out.event_year==year)&(out.cohort=='ALL')].to_string(index=False))
    print('\nYEAR',year,'H2 and control')
    print(out[(out.event_year==year)&(out.cohort!='ALL')].to_string(index=False))
print('Bootstrap resamples complete event clusters, not daily rows.')
