#!/usr/bin/env python3
import csv, os, shutil
R="reports"; D="data/historical/binance_um/BTCUSDT"
trade_path=R+"/G39_g9_shorts_swing_structure_dynamic_grid_trades.csv"
schedule_path=R+"/G39_swing_grid_schedule.csv"
m1=D+"/BTCUSDT_1m.csv"; m15=D+"/BTCUSDT_15m.csv"
for p in (trade_path,schedule_path,m1,m15):
    if not os.path.isfile(p): raise SystemExit("missing G39 replay input: "+p)
shutil.copyfile(m15,R+"/G39_15m.csv")
tr=[]
with open(trade_path,newline="") as f:
    for x in csv.DictReader(f):
        if x["sleeve"]=="dynamic_grid":
            x["entry_time_ms"]=int(x["entry_time_ms"]); x["exit_time_ms"]=int(x["exit_time_ms"])
            tr.append(x)
tr.sort(key=lambda x:x["entry_time_ms"])
with open(m1,newline="") as src,open(R+"/G39_trade_minutes.csv","w",newline="") as dst:
    rd=csv.reader(src); next(rd,None); next(rd,None); wr=csv.writer(dst)
    wr.writerow(["position_id","open_time_ms","open","high","low","close"])
    n=0; active=[]
    for row in rd:
        ts=int(row[0])
        while n<len(tr) and tr[n]["entry_time_ms"]<=ts:
            active.append(tr[n]); n+=1
        active=[x for x in active if x["exit_time_ms"]>=ts]
        for x in active: wr.writerow([x["position_id"],ts,row[2],row[3],row[4],row[5]])
page=r'''<!doctype html><html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>G39动态网格回放</title>
<style>
body{margin:0;background:#0b1220;color:#e8eef8;font:14px system-ui,"Microsoft Yahei"}main{max-width:1200px;margin:auto;padding:16px}.grid{display:grid;grid-template-columns:1fr 300px;gap:12px}.box{background:#111c2e;border:1px solid #263750;border-radius:10px;padding:12px}canvas{width:100%;height:420px;background:#0c1728}button{padding:7px 10px;background:#203653;color:white;border:1px solid #345071;border-radius:6px}input{width:100%}.list{max-height:500px;overflow:auto}.item{padding:8px;border-bottom:1px solid #263750;cursor:pointer;font-size:12px}.item:hover{background:#203653}.muted{color:#9aabc2;font-size:12px}.good{color:#36c98f}.bad{color:#ff6b78}@media(max-width:800px){.grid{grid-template-columns:1fr}}
</style><main><h2>G39 · 动态支撑—压力网格三年回放</h2><div class="muted" id="status">加载回放文件…</div><div class="grid"><section class="box"><button id="prev">上一根</button> <button id="play">播放</button> <button id="next">下一根</button> <button id="all">全局15m</button> <span id="mode" class="muted">15m全局</span><canvas id="cv" width="1100" height="500"></canvas><input id="seek" type="range" min="0" max="1" value="1"><p id="info" class="muted"></p></section><aside class="box"><b>动态网格交易</b><div id="trades" class="list"></div></aside></div></main>
<script>
var bars=[],levels=[],trades=[],mins=[],sel=null,view=[],at=0,timer=null;
function rows(s,skip){return s.trim().split(/\r?\n/).slice(skip).map(x=>x.split(","))}
function load(){Promise.all(["G39_15m.csv","G39_swing_grid_schedule.csv","G39_g9_shorts_swing_structure_dynamic_grid_trades.csv","G39_trade_minutes.csv"].map(x=>fetch(x).then(r=>r.text()))).then(function(a){
bars=rows(a[0],2).map(x=>({t:+x[0],o:+x[2],h:+x[3],l:+x[4],c:+x[5]}));
levels=rows(a[1],1).map(x=>({t:+x[1],active:x[3]==="1",valid:x[4]==="1",s:+x[5],r:+x[6]}));
trades=rows(a[2],1).filter(x=>x[3]==="dynamic_grid").map(x=>({id:+x[1],side:x[4],et:+x[6],xt:+x[7],ep:+x[9],xp:+x[10],p:+x[14],reason:x[25]}));
mins=rows(a[3],1).map(x=>({id:+x[0],t:+x[1],o:+x[2],h:+x[3],l:+x[4],c:+x[5]}));
document.getElementById("status").textContent="已加载 "+bars.length+" 根15m K线；"+trades.length+" 笔网格交易；"+mins.length+" 条逐笔1m回放K线";
document.getElementById("trades").innerHTML=trades.map(function(t,i){return '<div class="item" data-i="'+i+'"><b>'+(t.side==="long"?"▲支撑多":"▼压力空")+' #'+t.id+'</b><br>'+new Date(t.et).toISOString().slice(0,16)+' → '+new Date(t.xt).toISOString().slice(0,16)+'<br><span class="'+(t.p>=0?"good":"bad")+'">净盈亏 '+t.p.toFixed(2)+' USDT</span></div>'}).join("");
Array.from(document.querySelectorAll(".item")).forEach(function(e){e.onclick=function(){choose(+e.dataset.i)}});view=bars;at=bars.length-1;draw();
}).catch(function(e){document.getElementById("status").textContent="回放数据读取失败："+e})}
function choose(i){sel=trades[i];view=mins.filter(x=>x.id===sel.id);at=view.length-1;document.getElementById("mode").textContent="交易 #"+sel.id+" · 1m";document.getElementById("info").textContent=sel.side+" 入场 "+sel.ep+" 出场 "+sel.xp+" 净盈亏 "+sel.p.toFixed(4)+" USDT · "+sel.reason;draw()}
function draw(){if(!view.length)return;var c=document.getElementById("cv"),g=c.getContext("2d"),W=c.width,H=c.height,end=Math.max(1,at+1),start=Math.max(0,end-100),v=view.slice(start,end);g.clearRect(0,0,W,H);var lo=Math.min.apply(null,v.map(x=>x.l)),hi=Math.max.apply(null,v.map(x=>x.h));if(sel){lo=Math.min(lo,sel.ep,sel.xp);hi=Math.max(hi,sel.ep,sel.xp)}var pad=(hi-lo)*.08||1;lo-=pad;hi+=pad;function X(i){return 50+i*(W-65)/Math.max(1,v.length-1)}function Y(p){return 20+(hi-p)*(H-45)/(hi-lo)}
g.strokeStyle="#263750";for(var k=0;k<5;k++){var yy=20+k*(H-45)/4;g.beginPath();g.moveTo(40,yy);g.lineTo(W-8,yy);g.stroke();g.fillStyle="#9aabc2";g.fillText((hi-k*(hi-lo)/4).toFixed(0),3,yy+3)}
v.forEach(function(b,i){var x=X(i);g.strokeStyle=b.c>=b.o?"#36c98f":"#ff6b78";g.fillStyle=g.strokeStyle;g.beginPath();g.moveTo(x,Y(b.h));g.lineTo(x,Y(b.l));g.stroke();g.fillRect(x-2,Y(Math.max(b.o,b.c)),4,Math.max(2,Y(Math.min(b.o,b.c))-Y(Math.max(b.o,b.c))))});
if(!sel){var t=v[v.length-1].t,z=null;levels.forEach(function(x){if(x.t<=t)z=x});if(z&&z.valid&&z.active){g.setLineDash([6,5]);g.strokeStyle="#36c98f";g.beginPath();g.moveTo(40,Y(z.s));g.lineTo(W-8,Y(z.s));g.stroke();g.strokeStyle="#ff6b78";g.beginPath();g.moveTo(40,Y(z.r));g.lineTo(W-8,Y(z.r));g.stroke();g.setLineDash([])}}
document.getElementById("seek").max=view.length-1;document.getElementById("seek").value=at;document.getElementById("info").textContent+=(sel?"":" 当前价 "+v[v.length-1].c.toFixed(1));}
function move(n){at=Math.max(0,Math.min(view.length-1,at+n));draw()}
document.getElementById("prev").onclick=function(){move(-1)};document.getElementById("next").onclick=function(){move(1)};document.getElementById("seek").oninput=function(e){at=+e.target.value;draw()};document.getElementById("all").onclick=function(){sel=null;view=bars;at=bars.length-1;document.getElementById("mode").textContent="15m全局";draw()};document.getElementById("play").onclick=function(){if(timer){clearInterval(timer);timer=null;this.textContent="播放"}else{var b=this;this.textContent="暂停";timer=setInterval(function(){if(at>=view.length-1){clearInterval(timer);timer=null;b.textContent="播放"}else move(1)},90)}};load();
</script></body></html>'''
with open(R+"/G39_replay.html","w",encoding="utf-8") as f:f.write(page)
print("G39 replay ready",len(trades),"trades")
