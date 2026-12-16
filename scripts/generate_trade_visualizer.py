#!/usr/bin/env python3
"""Generate an interactive HTML backtest viewer from AlphaTradingEngine ledgers."""
from __future__ import annotations
import argparse, csv, json, math
from pathlib import Path

REQUIRED = {"position_id","sleeve","side","entry_time_ms","exit_time_ms","entry_price","exit_price","net_pnl_usdt","exit_reason"}

def read_candles(path):
    rows=[]
    with path.open(encoding="utf-8", newline="") as f:
        if f.readline().strip() != "ALPHA_KLINES_V1":
            raise ValueError("Expected ALPHA_KLINES_V1 candle file")
        market=f.readline().strip()
        if not market.startswith("BTCUSDT,"):
            raise ValueError("Expected BTCUSDT candle file")
        interval=market.split(",",1)[1]
        for n,line in enumerate(f,3):
            if not line.strip(): continue
            v=line.rstrip("\r\n").split(",")
            if len(v)<7: raise ValueError(f"Invalid candle row {n}")
            c={"time":int(v[0])//1000,"open":float(v[2]),"high":float(v[3]),"low":float(v[4]),"close":float(v[5]),"volume":float(v[6])}
            if not all(math.isfinite(c[k]) for k in ("open","high","low","close","volume")): raise ValueError(f"Non-finite candle row {n}")
            rows.append(c)
    rows.sort(key=lambda x:x["time"])
    if not rows or any(a["time"]>=b["time"] for a,b in zip(rows,rows[1:])): raise ValueError("Candles must be non-empty with unique increasing timestamps")
    return interval, rows

def read_trades(paths):
    out=[]
    for path in paths:
        with path.open(encoding="utf-8-sig",newline="") as f:
            reader=csv.DictReader(f); missing=REQUIRED-set(reader.fieldnames or [])
            if missing: raise ValueError(f"{path}: missing columns {sorted(missing)}")
            for n,r in enumerate(reader,2):
                try:
                    t=dict(r)
                    for k in ("entry_time_ms","exit_time_ms"): t[k]=int(float(r[k]))
                    for k in ("entry_price","exit_price","net_pnl_usdt"): t[k]=float(r[k])
                    t["position_id"]=str(r["position_id"]); t["side"]=str(r["side"]).lower()
                    t["sleeve"]=str(r.get("sleeve") or "unknown"); t["group"]=str(r.get("group") or path.stem)
                    t["exit_reason"]=str(r.get("exit_reason") or "unknown")
                    t["initial_stop_price"]=float(r["initial_stop_price"]) if r.get("initial_stop_price") else None
                    if t["exit_time_ms"]<t["entry_time_ms"]: raise ValueError("exit precedes entry")
                    if not all(math.isfinite(t[k]) for k in ("entry_price","exit_price","net_pnl_usdt")): raise ValueError("non-finite values")
                except (ValueError,TypeError) as e: raise ValueError(f"{path}:{n}: invalid trade: {e}") from e
                out.append(t)
    return sorted(out,key=lambda t:(t["entry_time_ms"],t["position_id"]))

HTML = r"""<!doctype html><html lang="zh-CN"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>AlphaTradingEngine · Trade Visualizer</title>
<script src="https://unpkg.com/lightweight-charts@4.2.2/dist/lightweight-charts.standalone.production.js"></script>
<style>
:root{color-scheme:dark;--bg:#0b1220;--panel:#111c2e;--line:#24334a;--muted:#8fa2bd;--text:#e8eef7;--green:#20c997;--red:#ff647c}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:14px/1.5 system-ui,sans-serif}
header{padding:16px 20px;border-bottom:1px solid var(--line);display:flex;justify-content:space-between;gap:12px;flex-wrap:wrap}h1{font-size:18px;margin:0}.muted{color:var(--muted);font-size:12px}
.metrics{display:grid;grid-template-columns:repeat(4,1fr);gap:10px;padding:12px 16px}.metric,.panel{background:var(--panel);border:1px solid var(--line);border-radius:9px}.metric{padding:10px}.metric span,.detail span{display:block;color:var(--muted);font-size:11px}.metric b{font-size:18px}
main{padding:0 16px 16px;display:grid;grid-template-columns:minmax(290px,370px) minmax(0,1fr);gap:12px}.panel{overflow:hidden}.panel h2{font-size:13px;margin:0;padding:11px 13px;border-bottom:1px solid var(--line)}
.filters,.tools{display:grid;grid-template-columns:1fr 1fr;gap:7px;padding:9px;border-bottom:1px solid var(--line)}
input,select,button{background:#0b1423;border:1px solid #30435e;color:var(--text);border-radius:6px;padding:8px;min-width:0}button{cursor:pointer;background:#1b3453}
#tradeList{max-height:calc(100vh - 260px);overflow:auto}.trade{padding:9px 11px;border-bottom:1px solid #1d2b40;cursor:pointer;display:grid;grid-template-columns:1fr auto;gap:2px 8px}.trade:hover,.trade.active{background:#1b2c44}
.positive{color:var(--green)}.negative{color:var(--red)}.meta{color:var(--muted);font-size:11px}
#chart{height:570px;width:100%;touch-action:none;overscroll-behavior:contain}.tools{display:flex;align-items:center;flex-wrap:wrap}.details{display:grid;grid-template-columns:repeat(4,1fr);gap:8px;padding:11px;border-top:1px solid var(--line)}.detail b{overflow-wrap:anywhere}
@media(max-width:900px){main{grid-template-columns:1fr}.metrics{grid-template-columns:repeat(2,1fr)}#tradeList{max-height:300px}#chart{height:430px}.details{grid-template-columns:repeat(2,1fr)}}
</style></head><body>
<header><div><h1>AlphaTradingEngine · 交易可视化复盘</h1><div class="muted">BTCUSDT · 多周期K线 · 点击交割单定位买卖点</div></div><div class="muted" id="datasetInfo"></div></header>
<section class="metrics"><div class="metric"><span>交易笔数</span><b id="count">—</b></div><div class="metric"><span>净盈亏 USDT</span><b id="pnl">—</b></div><div class="metric"><span>盈利比例</span><b id="win">—</b></div><div class="metric"><span>平均每笔</span><b id="avg">—</b></div></section>
<main><section class="panel"><h2>交割单 · 点击查看图表</h2>
<div class="filters"><input id="q" placeholder="搜索编号 / 回测组"><select id="sleeve"><option value="">全部模块</option><option value="trend">趋势</option><option value="dynamic_grid">网格</option></select><select id="side"><option value="">多空全部</option><option value="long">多头</option><option value="short">空头</option></select><select id="result"><option value="">盈亏全部</option><option value="win">盈利</option><option value="loss">亏损</option></select></div><div id="tradeList"></div></section>
<section class="panel"><h2>K线与买卖点</h2><div class="tools" id="timeframes"></div><div class="tools"><button id="tradeRange">定位完整交易区间</button><button id="entryRange">只看入场附近</button><button id="fit">显示全部行情</button><span class="muted" id="status"></span></div><div id="chart"></div><div class="details" id="details"><div class="detail"><span>当前交易</span><b>请从左侧选择交割单</b></div></div></section></main>
<script>
const CANDLESETS=__CANDLESETS__,TRADES=__TRADES__;
const money=n=>Number(n).toLocaleString('en-US',{minimumFractionDigits:2,maximumFractionDigits:2});
const esc=s=>String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;').replace(/'/g,'&#39;');
const date=ms=>new Date(ms).toISOString().replace('T',' ').slice(0,16)+' UTC';
const el=id=>document.getElementById(id), chartBox=el('chart');
const chart=LightweightCharts.createChart(chartBox,{width:chartBox.clientWidth,height:570,layout:{background:{color:'#111c2e'},textColor:'#b9c8dc'},grid:{vertLines:{color:'#1d2b40'},horzLines:{color:'#1d2b40'}},timeScale:{timeVisible:true,borderColor:'#2b3d55'},rightPriceScale:{borderColor:'#2b3d55'},handleScroll:{mouseWheel:true,pressedMouseMove:true,horzTouchDrag:true,vertTouchDrag:false},handleScale:{mouseWheel:true,pinch:true,axisPressedMouseMove:true}});
const series=chart.addCandlestickSeries({upColor:'#20c997',downColor:'#ff647c',borderUpColor:'#20c997',borderDownColor:'#ff647c',wickUpColor:'#20c997',wickDownColor:'#ff647c'});
let currentInterval='15m',CANDLES=CANDLESETS[currentInterval]||Object.values(CANDLESETS)[0];series.setData(CANDLES);
let active=null,lines=[];
function clearLines(){lines.forEach(x=>series.removePriceLine(x));lines=[]}
function line(price,title,color){if(Number.isFinite(price)&&price>0)lines.push(series.createPriceLine({price,title,color,lineWidth:1,lineStyle:2,axisLabelVisible:true}))}
function setRange(t,entryOnly){const a=t.entry_time_ms/1000,b=t.exit_time_ms/1000,pad=entryOnly?43200:Math.max(43200,Math.min((b-a)*.15,259200));chart.timeScale().setVisibleRange({from:Math.max(CANDLES[0].time,a-pad),to:Math.min(CANDLES[CANDLES.length-1].time,b+pad)})}
function selectTrade(t){active=t;clearLines();line(t.entry_price,'ENTRY',t.side==='long'?'#20c997':'#ff647c');line(t.exit_price,'EXIT',t.net_pnl_usdt>=0?'#20c997':'#ff647c');line(t.initial_stop_price,'INITIAL STOP','#ffb454');
const markerTime=ms=>{const target=Math.floor(ms/1000);let lo=0,hi=CANDLES.length-1;while(lo<hi){const mid=(lo+hi)>>1;if(CANDLES[mid].time<target)lo=mid+1;else hi=mid;}if(lo>0&&Math.abs(CANDLES[lo-1].time-target)<Math.abs(CANDLES[lo].time-target))lo--;return CANDLES[lo].time;};
series.setMarkers([{time:markerTime(t.entry_time_ms),position:t.side==='long'?'belowBar':'aboveBar',color:t.side==='long'?'#20c997':'#ff647c',shape:t.side==='long'?'arrowUp':'arrowDown',text:'入场 '+t.side.toUpperCase()},{time:markerTime(t.exit_time_ms),position:t.side==='long'?'aboveBar':'belowBar',color:t.net_pnl_usdt>=0?'#20c997':'#ff647c',shape:'circle',text:'平仓 '+t.exit_reason}]);
setRange(t,false);el('status').textContent=t.group+' · #'+t.position_id+' · '+t.exit_reason;
document.querySelectorAll('.trade').forEach(x=>x.classList.toggle('active',x.dataset.key===t.position_id+'|'+t.group));
const fields=[['模块',t.sleeve],['方向',t.side],['入场时间',date(t.entry_time_ms)],['平仓时间',date(t.exit_time_ms)],['入场价格',money(t.entry_price)],['平仓价格',money(t.exit_price)],['初始止损',t.initial_stop_price?money(t.initial_stop_price):'—'],['净盈亏',money(t.net_pnl_usdt)+' USDT'],['退出原因',t.exit_reason],['回测组',t.group]];
el('details').innerHTML=fields.map(x=>'<div class="detail"><span>'+esc(x[0])+'</span><b>'+esc(x[1])+'</b></div>').join('');
}
function filtered(){const q=el('q').value.toLowerCase(),s=el('sleeve').value,d=el('side').value,r=el('result').value;return TRADES.filter(t=>(!q||(t.position_id+' '+t.group).toLowerCase().includes(q))&&(!s||t.sleeve===s)&&(!d||t.side===d)&&(!r||(r==='win'?t.net_pnl_usdt>0:t.net_pnl_usdt<=0)))}
function render(){const rows=filtered();el('tradeList').innerHTML=rows.map(t=>'<div class="trade" data-key="'+esc(t.position_id)+'|'+esc(t.group)+'"><div><b>#'+esc(t.position_id)+' · '+esc(t.side.toUpperCase())+'</b><div class="meta">'+esc(t.sleeve)+' · '+esc(t.group)+' · '+date(t.entry_time_ms)+'</div></div><b class="'+(t.net_pnl_usdt>=0?'positive':'negative')+'">'+(t.net_pnl_usdt>=0?'+':'')+money(t.net_pnl_usdt)+'</b><div class="meta">'+t.exit_reason+'</div><div class="meta">'+date(t.exit_time_ms)+'</div></div>').join('')||'<div class="meta" style="padding:20px">没有符合条件的交割单</div>';
document.querySelectorAll('.trade').forEach(x=>x.addEventListener('click',()=>{const p=x.dataset.key.split('|');const t=TRADES.find(z=>z.position_id===p[0]&&z.group===p[1]);if(t)selectTrade(t)}))}
const total=TRADES.reduce((a,t)=>a+t.net_pnl_usdt,0),wins=TRADES.filter(t=>t.net_pnl_usdt>0).length;
el('count').textContent=TRADES.length.toLocaleString();el('pnl').textContent=money(total);el('pnl').className=total>=0?'positive':'negative';el('win').textContent=TRADES.length?(100*wins/TRADES.length).toFixed(2)+'%':'—';el('avg').textContent=TRADES.length?money(total/TRADES.length):'—';el('datasetInfo').textContent=Object.entries(CANDLESETS).map(([k,v])=>k+':'+v.length).join(' · ')+' 根K线数据 · '+TRADES.length.toLocaleString()+' 笔交割单';
['q','sleeve','side','result'].forEach(id=>el(id).addEventListener('input',render));el('tradeRange').onclick=()=>active&&setRange(active,false);el('entryRange').onclick=()=>active&&setRange(active,true);el('fit').onclick=()=>chart.timeScale().fitContent();
const intervals=['5m','15m','30m','1h','4h','1d'];
function switchInterval(tf){if(!CANDLESETS[tf])return;currentInterval=tf;CANDLES=CANDLESETS[tf];series.setData(CANDLES);clearLines();document.querySelectorAll('[data-tf]').forEach(b=>b.style.background=b.dataset.tf===tf?'#28527d':'#1b3453');if(active)selectTrade(active);else chart.timeScale().fitContent();el('status').textContent='当前周期 '+tf;}
const tfBox=el('timeframes');tfBox.innerHTML=intervals.filter(tf=>CANDLESETS[tf]).map(tf=>'<button data-tf="'+tf+'">'+tf+'</button>').join('');tfBox.querySelectorAll('[data-tf]').forEach(b=>b.addEventListener('click',()=>switchInterval(b.dataset.tf)));
render();switchInterval('15m');if(TRADES.length)selectTrade(TRADES[0]);window.addEventListener('resize',()=>chart.applyOptions({width:chartBox.clientWidth}));
</script></body></html>"""

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--candles",required=True,action="append",type=Path)
    p.add_argument("--trades",required=True,action="append",type=Path)
    p.add_argument("--output",required=True,type=Path)
    a=p.parse_args()
    candles={}
    for candle_path in a.candles:
        interval, rows = read_candles(candle_path)
        candles[interval] = rows
    if "15m" not in candles:
        raise ValueError("15m candle set is required as the default view")
    trades=read_trades(a.trades)
    data=json.dumps(candles,separators=(",",":"),allow_nan=False).replace("<","\\u003c")
    ledger=json.dumps(trades,separators=(",",":"),allow_nan=False).replace("<","\\u003c")
    a.output.parent.mkdir(parents=True,exist_ok=True)
    a.output.write_text(HTML.replace("__CANDLESETS__",data).replace("__TRADES__",ledger),encoding="utf-8")
    print(f"trade_visualizer: {a.output} | intervals={list(candles)} | trades={len(trades)}")
if __name__=="__main__": main()
