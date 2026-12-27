#!/usr/bin/env python3
"""Round 26: test lagged state transmission between adjacent BTC timeframes.

Builds 15m/1h/4h/1d OHLC from 1m trade bars. State: bull if close > EMA(slow)
and EMA(fast) > EMA(slow), bear symmetrically, else neutral. Child flips are
compared with stable directional child-state controls. Parent pre-state uses
only parent candles closed strictly before the child signal. Controls are
thinned to one per 7-day block and matched stratum; confidence intervals use
weekly block bootstrap. Descriptive research only, not causal inference.
"""
import argparse
from pathlib import Path
import numpy as np
import pandas as pd


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--price-bars', required=True)
    ap.add_argument('--out-dir', default='/tmp/round26')
    ap.add_argument('--bootstrap', type=int, default=3000)
    ap.add_argument('--seed', type=int, default=260625)
    ap.add_argument('--fast-ema', type=int, default=20)
    ap.add_argument('--slow-ema', type=int, default=50)
    args = ap.parse_args()
    if args.fast_ema <= 0 or args.slow_ema <= args.fast_ema:
        raise ValueError('Require 0 < fast-ema < slow-ema')
    out = Path(args.out_dir); out.mkdir(parents=True, exist_ok=True)
    raw = pd.read_csv(args.price_bars, usecols=[
        'timestamp_ms','trade_open','trade_high','trade_low','trade_close'])
    raw['ts'] = pd.to_datetime(raw.timestamp_ms, unit='ms', utc=True)
    raw = raw.set_index('ts').sort_index()
    frames = {'15m':'15min','1h':'1h','4h':'4h','1d':'1D'}
    periods = {'15m':pd.Timedelta(minutes=15),'1h':pd.Timedelta(hours=1),
               '4h':pd.Timedelta(hours=4),'1d':pd.Timedelta(days=1)}
    bars = {}
    for name, rule in frames.items():
        b = raw.resample(rule, label='left', closed='left').agg({
            'trade_open':'first','trade_high':'max','trade_low':'min',
            'trade_close':'last'}).dropna()
        b['ema_fast'] = b.trade_close.ewm(
            span=args.fast_ema, adjust=False, min_periods=args.fast_ema).mean()
        b['ema_slow'] = b.trade_close.ewm(
            span=args.slow_ema, adjust=False, min_periods=args.slow_ema).mean()
        state = np.where((b.trade_close>b.ema_slow)&(b.ema_fast>b.ema_slow), 1,
                np.where((b.trade_close<b.ema_slow)&(b.ema_fast<b.ema_slow), -1, 0)).astype(np.int8)
        state[b[['ema_fast','ema_slow']].isna().any(axis=1).to_numpy()] = 9
        bars[name] = (b.index.asi8 + periods[name].value, state)

    records = []
    for child, parent in [('15m','1h'),('1h','4h'),('4h','1d')]:
        ct, cs = bars[child]; pt, ps = bars[parent]
        previous = np.r_[9, cs[:-1]]
        parent_idx = np.searchsorted(pt, ct, side='left') - 1
        valid = ((parent_idx >= 0) & (parent_idx + 8 < len(ps)) &
                 (ps[np.maximum(parent_idx,0)] != 9))
        masks = [('flip', np.isin(cs,[1,-1]) & (previous != cs)),
                 ('stable_control', np.isin(cs,[1,-1]) & (previous == cs))]
        for kind, mask in masks:
            for i in np.flatnonzero(mask & valid):
                direction = int(cs[i]); pi = int(parent_idx[i])
                parent_state = int(ps[pi])
                if parent_state == direction:
                    continue
                t = pd.Timestamp(ct[i], tz='UTC')
                future = ps[pi+1:pi+9]
                row = {'child':child,'parent':parent,'time':t,'year':t.year,
                       'week':t.floor('7D').strftime('%Y-%m-%d'),
                       'direction':{1:'bull',-1:'bear'}[direction],
                       'parent_pre_state':{1:'bull',-1:'bear',0:'neutral'}[parent_state],
                       'kind':kind}
                for horizon in [1,2,4,8]:
                    row[f'y{horizon}'] = int(np.any(future[:horizon] == direction))
                records.append(row)
    observations = pd.DataFrame(records)
    flips = observations[observations.kind=='flip'].copy()
    controls = observations[observations.kind=='stable_control'].copy()
    controls = controls.groupby(
        ['child','parent','year','week','direction','parent_pre_state'],
        group_keys=False).sample(n=1, random_state=args.seed)
    data = pd.concat([flips,controls],ignore_index=True).sort_values(
        ['child','time','kind'])
    data.to_csv(out/'round26_transition_observations.csv',index=False)

    rng = np.random.default_rng(args.seed)
    summaries = []
    for (child,parent), group in data.groupby(['child','parent']):
        for horizon in [1,2,4,8]:
            target = f'y{horizon}'; strata=[]
            for _, s in group.groupby(['year','direction','parent_pre_state']):
                a=s[s.kind=='flip']; b=s[s.kind=='stable_control']
                if len(a) and len(b):
                    av=a.groupby('week')[target].mean().to_numpy()
                    bv=b.groupby('week')[target].mean().to_numpy()
                    strata.append((av,bv,len(a),len(b),a[target].mean(),b[target].mean()))
            if not strata: continue
            point=float(np.mean([x[4]-x[5] for x in strata]))
            boot=np.empty(args.bootstrap)
            for k in range(args.bootstrap):
                diffs=[]
                for av,bv,*_ in strata:
                    diffs.append(rng.choice(av,len(av),replace=True).mean() -
                                 rng.choice(bv,len(bv),replace=True).mean())
                boot[k]=np.mean(diffs)
            summaries.append({
                'child':child,'parent':parent,'horizon_parent_bars':horizon,
                'matched_strata':len(strata),'flip_n':sum(x[2] for x in strata),
                'control_n':sum(x[3] for x in strata),
                'flip_rate_stratified':np.mean([x[4] for x in strata]),
                'control_rate_stratified':np.mean([x[5] for x in strata]),
                'risk_difference':point,
                'block_bootstrap_95_low':np.quantile(boot,.025),
                'block_bootstrap_95_high':np.quantile(boot,.975)})
    result=pd.DataFrame(summaries)
    result.to_csv(out/'round26_transition_summary.csv',index=False)
    print('Bars:', {k:len(v[0]) for k,v in bars.items()})
    print('Observations:', data.groupby(['child','kind']).size().to_dict())
    print(result.to_string(index=False))


if __name__ == '__main__':
    main()
