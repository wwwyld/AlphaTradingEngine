#!/usr/bin/env python3
"""Assemble a compact browser-based G40 multi-timeframe replay."""
import argparse, csv, json, math, os
from datetime import datetime, timedelta, timezone

def rows(path):
    with open(path, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f))

def summary(path):
    out = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            if "=" not in line: continue
            k, v = line.strip().split("=", 1)
            try: out[k] = float(v)
            except ValueError: out[k] = v
    return out

def dump(path, value):
    with open(path, "w", encoding="utf-8") as f:
        json.dump(value, f, ensure_ascii=False, separators=(",", ":"))

def number(value, default=0.0):
    try:
        parsed = float(value)
    except (TypeError, ValueError):
        return default
    return parsed if math.isfinite(parsed) else default

def build_market(source, data_dir):
    os.makedirs(data_dir, exist_ok=True)
    widths = {"15m":900000, "1h":3600000, "4h":14400000, "1d":86400000}
    groups = {k:{} for k in ["15m","1h","4h","1d","1w","1M"]}
    with open(source, newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            ts = int(r["timestamp_ms"])
            o,h,l,c = (float(r[k]) for k in ("trade_open","trade_high","trade_low","trade_close"))
            dt = datetime.fromtimestamp(ts/1000, timezone.utc)
            keys = {name:(ts//width)*width for name,width in widths.items()}
            monday = dt.date() - timedelta(days=dt.weekday())
            keys["1w"] = int(datetime(monday.year,monday.month,monday.day,tzinfo=timezone.utc).timestamp()*1000)
            keys["1M"] = int(datetime(dt.year,dt.month,1,tzinfo=timezone.utc).timestamp()*1000)
            for name,key in keys.items():
                v = groups[name].get(key)
                if v is None: groups[name][key] = [o,h,l,c]
                else: v[1]=max(v[1],h); v[2]=min(v[2],l); v[3]=c
    counts={}
    for name,buckets in groups.items():
        with open(os.path.join(data_dir,"market_"+name+".csv"),"w",newline="",encoding="utf-8") as f:
            w=csv.writer(f); w.writerow(["time","open","high","low","close"])
            for key in sorted(buckets): w.writerow([key//1000]+[format(x,".12g") for x in buckets[key]])
        counts[name]=len(buckets)
    return counts

def make_scenario(src, target, label, gate):
    os.makedirs(target,exist_ok=True)
    sm=summary(os.path.join(src,"G40_summary.txt"))
    trades=rows(os.path.join(src,"G40_trades.csv"))
    signals=rows(os.path.join(src,"G40_signals_15m.csv"))
    by_entry={int(s["signal_close_time_ms"])+1:s for s in signals}
    out_trades=[]; levs=[]; wins=0
    for r in trades:
        e=int(r["entry_time_ms"]); s=by_entry.get(e,{})
        pnl=float(r["net_pnl"]); lev=float(r["actual_gross_leverage"])
        wins += int(pnl>0); levs.append(lev)
        out_trades.append({
            "id":int(r["order_id"]),"entryTime":e//1000,"exitTime":int(r["exit_time_ms"])//1000,
            "entryPrice":float(r["entry_price"]),"exitPrice":float(r["exit_price"]),
            "stopPrice":float(r["stop_price"]),"targetPrice":float(s.get("target_price") or 0),
            "netPnl":pnl,"grossPnl":float(r["gross_pnl"]),
            "entryFee":float(r["entry_fee"]),"exitFee":float(r["exit_fee"]),
            "funding":float(r["funding"]),"exitReason":r["exit_reason"],
            "leverage":lev,"quantity":float(r["quantity"]),
            "approvedNotional":float(r["approved_notional"]),"stopRisk":float(r["stop_risk_usdt"]),
            "h1Fast":float(s.get("h1_fast_ema") or 0),"h1Slow":float(s.get("h1_slow_ema") or 0),
            "h4Fast":float(s.get("h4_fast_ema") or 0),"h4Slow":float(s.get("h4_slow_ema") or 0),
            "breakoutAtr":float(s.get("breakout_distance_atr") or 0),
            "stopAtr":float(s.get("stop_distance_atr") or 0),
            "weekly4Pct":number(s.get("weekly_momentum_4w_pct")),
            "weekly12Pct":number(s.get("weekly_momentum_12w_pct"))
        })
    out_signals=[{
        "time":(int(s["signal_close_time_ms"])+1)//1000,"close":float(s["signal_close"]),
        "gatePassed":int(float(s.get("weekly_gate_passed",1))),
        "weekly4Pct":number(s.get("weekly_momentum_4w_pct")),
        "weekly12Pct":number(s.get("weekly_momentum_12w_pct"))
    } for s in signals]
    equity=[{"time":int(r["timestamp_ms"])//1000,"equity":float(r["equity"])}
            for r in rows(os.path.join(src,"G40_daily_equity.csv"))]
    monthly=rows(os.path.join(src,"G40_monthly_breakdown.csv"))
    payload={
        "id":os.path.basename(target),"label":label,"gate":gate,"summary":sm,
        "trades":out_trades,"signals":out_signals,"dailyEquity":equity,"monthly":monthly,
        "stats":{"wins":wins,"winRate":100*wins/len(out_trades) if out_trades else 0,
                 "avgLeverage":sum(levs)/len(levs) if levs else 0,"maxLeverage":max(levs) if levs else 0}
    }
    dump(os.path.join(target,"scenario.json"),payload)
    return {"id":payload["id"],"label":label,"gate":gate,
            "return":float(sm.get("net_return_pct",0)),
            "drawdown":float(sm.get("max_drawdown_pct",0)),"trades":len(out_trades)}

HTML = r"""<!doctype html>
<html lang="zh-CN"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>AlphaTradingEngine G40 三年回测回放</title>
<script src="https://unpkg.com/lightweight-charts@4.2.2/dist/lightweight-charts.standalone.production.js"></script>
<style>
:root{color-scheme:dark;--bg:#0b1220;--panel:#111c2e;--line:#26364c;--muted:#94a3b8;--txt:#e5edf7;--green:#20b486;--red:#ef6262}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--txt);font:14px system-ui,-apple-system,"Segoe UI",sans-serif}
main{max-width:1500px;margin:auto;padding:20px}h1{font-size:22px;margin:0 0 4px}.sub,.note{color:var(--muted);font-size:11px}
.toolbar,.panel,.metric{background:var(--panel);border:1px solid var(--line);border-radius:9px}
.toolbar{display:flex;gap:12px;flex-wrap:wrap;align-items:end;padding:12px;margin:14px 0}
label{font-size:11px;color:var(--muted)}select,button{display:block;margin-top:4px;padding:8px;background:#17263b;color:var(--txt);border:1px solid #354b66;border-radius:6px}
button{cursor:pointer}.metrics{display:grid;grid-template-columns:repeat(6,1fr);gap:9px;margin-bottom:12px}
.metric{padding:11px}.metric small{color:var(--muted)}.metric strong{display:block;font-size:19px;margin-top:4px}
.green{color:var(--green)}.red{color:var(--red)}.grid{display:grid;grid-template-columns:minmax(0,1fr) 330px;gap:12px}
.panel{padding:12px;margin-bottom:12px;min-width:0}.chart{height:500px}.equity{height:180px}
.side{max-height:660px;overflow:auto}.trades,.months{width:100%;border-collapse:collapse;font-size:11px}
.trades th,.trades td,.months th,.months td{padding:7px 5px;border-bottom:1px solid var(--line);text-align:right;white-space:nowrap}
.trades th:first-child,.trades td:first-child,.months th:first-child,.months td:first-child{text-align:left}
.trades tr{cursor:pointer}.trades tr:hover,.trades tr.active{background:#203653}
.detail{display:grid;grid-template-columns:1fr 1fr;gap:5px;font-size:11px}.detail div{padding:6px;background:#0d1829;border-radius:4px}.detail b{display:block;color:var(--muted);font-size:10px;font-weight:400}
@media(max-width:950px){main{padding:10px}.grid{grid-template-columns:1fr}.metrics{grid-template-columns:repeat(3,1fr)}.side{max-height:none}.chart{height:400px}}
@media(max-width:520px){.metrics{grid-template-columns:repeat(2,1fr)}.chart{height:330px}}
</style></head><body><main>
<h1>AlphaTradingEngine · G40 三年回测回放</h1>
<div class="sub">BTCUSDT · 2023-12-01 至 2026-11-30 UTC · 离线回测；不连接交易账户、不发送订单</div>
<div class="toolbar">
<label>实验组<select id="scenario"></select></label>
<label>K线周期<select id="tf"><option value="15m">15分钟</option><option value="1h">1小时</option><option value="4h">4小时</option><option value="1d">日线</option><option value="1w">周线</option><option value="1M">月线</option></select></label>
<label>交易筛选<select id="filter"><option value="all">全部交易</option><option value="stop_loss">止损</option><option value="take_profit">止盈</option><option value="trend_regime_handoff">状态切换</option></select></label>
<label><input type="checkbox" id="signals"> 显示 G9 候选信号</label><button id="fit">适配全部K线</button>
</div>
<div class="metrics" id="metrics"></div>
<div class="grid"><section>
<div class="panel"><h2>多周期 K 线 · 实际开仓 / 平仓点</h2><div id="price" class="chart"></div><div class="note">拖动平移、滚轮缩放；点击交割单定位到交易区间，并显示入场、止损、目标价格线。</div></div>
<div class="panel"><h2>账户权益（日终）</h2><div id="equity" class="equity"></div></div>
<div class="panel"><h2>月度表现</h2><div style="overflow:auto"><table id="monthly" class="months"></table></div></div>
</section><aside>
<div class="panel"><h2>交割单 <span id="count" class="sub"></span></h2><div class="side"><table id="trades" class="trades"></table></div></div>
<div class="panel"><h2>交易详情</h2><div id="detail" class="detail">点击一笔交易。</div></div>
</aside></div>
<div class="note">收益已计入手续费、滑点和资金费；强平使用标记价格与分档维持保证金。止损风险预算不保证跳空时的最大损失。</div>
</main>
<script>
const $=id=>document.getElementById(id);
let manifest=[],current=null,chart=null,candle=null,eqChart=null,eqLine=null,lines=[],selected=null,cache={};
const n=(v,d=2)=>Number(v||0).toLocaleString('en-US',{minimumFractionDigits:d,maximumFractionDigits:d});
const dt=t=>new Date(t*1000).toISOString().replace('T',' ').slice(0,16);
const money=v=>n(v)+' USDT',pct=v=>n(v)+'%';
const reason=v=>v==='stop_loss'?'止损':v==='take_profit'?'止盈':'状态切换';
async function market(tf){if(cache[tf])return cache[tf];const raw=await(await fetch('./data/market_'+tf+'.csv')).text();cache[tf]=raw.trim().split(/\r?\n/).slice(1).map(x=>{const a=x.split(',');return{time:+a[0],open:+a[1],high:+a[2],low:+a[3],close:+a[4]}});return cache[tf]}
function clearLines(){for(const x of lines){try{candle.removePriceLine(x)}catch(e){}}lines=[]}
function markerTime(t){const tf=$('tf').value;if(tf==='1M'){const d=new Date(t*1000);return Date.UTC(d.getUTCFullYear(),d.getUTCMonth(),1)/1000}if(tf==='1w'){const d=new Date(t*1000);d.setUTCHours(0,0,0,0);d.setUTCDate(d.getUTCDate()-((d.getUTCDay()+6)%7));return d.getTime()/1000}const seconds={'15m':900,'1h':3600,'4h':14400,'1d':86400}[tf];return Math.floor(t/seconds)*seconds}
function markers(){if(!current)return;const a=[];current.trades.forEach(t=>{a.push({time:markerTime(t.entryTime),position:'aboveBar',color:'#ef6262',shape:'arrowDown',text:'空开 #'+t.id});a.push({time:markerTime(t.exitTime),position:'belowBar',color:t.netPnl>=0?'#20b486':'#f59e0b',shape:'arrowUp',text:(t.netPnl>=0?'+':'')+n(t.netPnl,0)})});if($('signals').checked)current.signals.forEach(s=>a.push({time:markerTime(s.time),position:'aboveBar',color:s.gatePassed?'#64748b':'#f59e0b',shape:'circle',text:''}));a.sort((x,y)=>x.time-y.time);candle.setMarkers(a)}
async function loadTf(){const data=await market($('tf').value);candle.setData(data);markers();chart.timeScale().fitContent()}
function metrics(){const s=current.summary,st=current.stats,r=+s.net_return_pct||0;const vals=[['最终权益',money(s.final_wallet_usdt)],['三年净收益',pct(r)],['最大回撤',pct(s.max_drawdown_pct)],['成交笔数',s.closed_trades||0],['胜率',pct(st.winRate)],['平均实际杠杆',n(st.avgLeverage,2)+'x']];$('metrics').innerHTML=vals.map((x,i)=>'<div class="metric"><small>'+x[0]+'</small><strong class="'+(i===1?(r>=0?'green':'red'):i===2?'red':'')+'">'+x[1]+'</strong></div>').join('')}
function tradeTable(){const f=$('filter').value,ts=current.trades.filter(t=>f==='all'||t.exitReason===f);$('count').textContent=ts.length+' / '+current.trades.length;$('trades').innerHTML='<thead><tr><th># / 入场</th><th>净盈亏</th><th>退出</th></tr></thead><tbody>'+ts.map(t=>'<tr data-id="'+t.id+'" class="'+(selected&&selected.id===t.id?'active':'')+'"><td>#'+t.id+'<br>'+dt(t.entryTime)+'</td><td class="'+(t.netPnl>=0?'green':'red')+'">'+(t.netPnl>=0?'+':'')+n(t.netPnl)+'</td><td>'+reason(t.exitReason)+'</td></tr>').join('')+'</tbody>';$('trades').querySelectorAll('tr[data-id]').forEach(tr=>tr.onclick=()=>selectTrade(+tr.dataset.id))}
function detail(t){if(!t){$('detail').textContent='点击一笔交易。';return}const vals=[['入场',dt(t.entryTime)],['出场',dt(t.exitTime)],['入场价',n(t.entryPrice)],['出场价',n(t.exitPrice)],['止损',n(t.stopPrice)],['目标',t.targetPrice?n(t.targetPrice):'—'],['净盈亏',money(t.netPnl)],['杠杆',n(t.leverage,2)+'x'],['名义仓位',money(t.approvedNotional)],['止损风险',money(t.stopRisk)],['手续费',money(t.entryFee+t.exitFee)],['资金费',money(t.funding)],['H1 EMA快/慢',n(t.h1Fast,1)+' / '+n(t.h1Slow,1)],['H4 EMA快/慢',n(t.h4Fast,1)+' / '+n(t.h4Slow,1)],['周4周动量',pct(t.weekly4Pct)],['周12周动量',pct(t.weekly12Pct)],['突破距离ATR',n(t.breakoutAtr)],['止损距离ATR',n(t.stopAtr)]];$('detail').innerHTML=vals.map(x=>'<div><b>'+x[0]+'</b>'+x[1]+'</div>').join('')}
function selectTrade(id){selected=current.trades.find(t=>t.id===id);if(!selected)return;tradeTable();detail(selected);clearLines();const t=selected;[[t.entryPrice,'#60a5fa','入场'],[t.stopPrice,'#ef6262','止损'],[t.targetPrice,'#20b486','目标']].forEach(x=>{if(x[0]>0)lines.push(candle.createPriceLine({price:x[0],color:x[1],lineWidth:1,lineStyle:2,title:x[2],axisLabelVisible:true}))});chart.timeScale().setVisibleRange({from:Math.max(0,t.entryTime-21600),to:t.exitTime+21600})}
function equity(){eqLine.setData(current.dailyEquity.map(x=>({time:x.time,value:x.equity})));eqChart.timeScale().fitContent()}
function monthly(){const a=current.monthly;$('monthly').innerHTML='<thead><tr><th>月份</th><th>笔数</th><th>胜</th><th>净盈亏</th><th>收益</th></tr></thead><tbody>'+a.map(r=>'<tr><td>'+r.period+'</td><td>'+r.trades+'</td><td>'+r.wins+'</td><td class="'+(+r.realized_net_pnl_usdt>=0?'green':'red')+'">'+n(r.realized_net_pnl_usdt)+'</td><td class="'+(+r.return_pct>=0?'green':'red')+'">'+pct(r.return_pct)+'</td></tr>').join('')+'</tbody>'}
async function scenario(id){current=await(await fetch('./data/scenarios/'+id+'/scenario.json')).json();selected=null;metrics();tradeTable();detail(null);equity();monthly();clearLines();await loadTf()}
async function init(){manifest=await(await fetch('./data/manifest.json')).json();$('scenario').innerHTML=manifest.map(x=>'<option value="'+x.id+'">'+x.label+'</option>').join('');chart=LightweightCharts.createChart($('price'),{layout:{background:{color:'#111c2e'},textColor:'#cbd5e1'},grid:{vertLines:{color:'#1e2a3d'},horzLines:{color:'#1e2a3d'}},rightPriceScale:{borderColor:'#334155'},timeScale:{borderColor:'#334155',timeVisible:true},crosshair:{mode:1}});candle=chart.addCandlestickSeries({upColor:'#20b486',downColor:'#ef6262',borderVisible:false,wickUpColor:'#20b486',wickDownColor:'#ef6262'});eqChart=LightweightCharts.createChart($('equity'),{layout:{background:{color:'#111c2e'},textColor:'#cbd5e1'},grid:{vertLines:{color:'#1e2a3d'},horzLines:{color:'#1e2a3d'}},timeScale:{borderColor:'#334155'}});eqLine=eqChart.addLineSeries({color:'#60a5fa',lineWidth:2});$('scenario').onchange=e=>scenario(e.target.value);$('tf').onchange=loadTf;$('filter').onchange=tradeTable;$('signals').onchange=markers;$('fit').onclick=()=>chart.timeScale().fitContent();new ResizeObserver(()=>{chart.applyOptions({width:$('price').clientWidth,height:$('price').clientHeight});eqChart.applyOptions({width:$('equity').clientWidth,height:$('equity').clientHeight})}).observe($('price'));await scenario('baseline-full5x')}
init().catch(e=>document.body.insertAdjacentHTML('beforeend','<pre style="color:#f88">'+String(e)+'</pre>'));
</script></body></html>"""

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--baseline",required=True);p.add_argument("--risk",required=True)
    p.add_argument("--weekly12",required=True);p.add_argument("--weekly4-12",required=True)
    p.add_argument("--out",required=True);a=p.parse_args()
    data=os.path.join(a.out,"g40","data")
    counts=build_market(os.path.join(a.baseline,"G40_price_bars_1m.csv"),data)
    defs=[
      ("baseline-full5x","G40 · 全仓5倍基线",a.baseline,"无宏观过滤 · 全仓5x"),
      ("risk-0p5pct","无过滤 · 0.5%止损风险",os.path.join(a.risk,"g40-risk-0p5pct"),"止损风险0.5% · 5x上限"),
      ("risk-1pct","无过滤 · 1%止损风险",os.path.join(a.risk,"g40-risk-1pct"),"止损风险1% · 5x上限"),
      ("risk-2pct","无过滤 · 2%止损风险",os.path.join(a.risk,"g40-risk-2pct"),"止损风险2% · 5x上限"),
      ("weekly12-full5x","周12过滤 · 全仓5倍",os.path.join(a.weekly12,"g40-weekly12-full5x"),"周12周动量必须为负"),
      ("weekly12-risk-0p5pct","周12过滤 · 0.5%风险",os.path.join(a.weekly12,"g40-weekly12-risk-0p5pct"),"周12周动量负 · 0.5%风险"),
      ("weekly12-risk-1pct","周12过滤 · 1%风险",os.path.join(a.weekly12,"g40-weekly12-risk-1pct"),"周12周动量负 · 1%风险"),
      ("weekly12-risk-2pct","周12过滤 · 2%风险",os.path.join(a.weekly12,"g40-weekly12-risk-2pct"),"周12周动量负 · 2%风险"),
      ("weekly4-12-full5x","周4+周12过滤 · 全仓5倍",os.path.join(a.weekly4_12,"g40-weekly4-12-full5x"),"周4与周12动量都为负"),
      ("weekly4-12-risk-0p5pct","周4+周12过滤 · 0.5%风险",os.path.join(a.weekly4_12,"g40-weekly4-12-risk-0p5pct"),"周4与周12动量负 · 0.5%风险"),
      ("weekly4-12-risk-1pct","周4+周12过滤 · 1%风险",os.path.join(a.weekly4_12,"g40-weekly4-12-risk-1pct"),"周4与周12动量负 · 1%风险"),
      ("weekly4-12-risk-2pct","周4+周12过滤 · 2%风险",os.path.join(a.weekly4_12,"g40-weekly4-12-risk-2pct"),"周4与周12动量负 · 2%风险")]
    out=[];sd=os.path.join(data,"scenarios")
    for sid,label,src,gate in defs:out.append(make_scenario(src,os.path.join(sd,sid),label,gate))
    dump(os.path.join(data,"manifest.json"),out)
    os.makedirs(os.path.join(a.out,"g40"),exist_ok=True)
    with open(os.path.join(a.out,"g40","index.html"),"w",encoding="utf-8") as f:f.write(HTML)
    with open(os.path.join(a.out,"index.html"),"w",encoding="utf-8") as f:
        f.write('<!doctype html><html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>AlphaTradingEngine Research</title><body style="font:16px system-ui;max-width:820px;margin:48px auto;padding:0 20px;background:#0b1220;color:#e5edf7"><h1>AlphaTradingEngine 研究回放</h1><p><a style="color:#60a5fa" href="./g40/">打开 G40 三年多周期 K 线与交易回放</a></p></body></html>')
    print("G40 replay built",counts,"scenarios",len(out))

if __name__=="__main__":main()
