// Local dashboard page (served at "/"). Charts use Chart.js from cdnjs, icons from Tabler.
#pragma once
#include <pgmspace.h>
#include "eb3a_image.h"

static const char DASHBOARD_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#f4f5f7">
<title>EB3A</title>
<link rel="stylesheet" href="https://cdn.jsdelivr.net/npm/@tabler/icons-webfont@3.19.0/dist/tabler-icons.min.css">
<style>
:root{--bg:#f4f5f7;--card:#fff;--text:#1d1d1f;--muted:#6e6e73;--line:#e2e3e7;--soft:#f1f2f5;--green:#1d9e75;--orange:#ef9f27;--blue:#378add;--red:#e24b4a}
@media (prefers-color-scheme:dark){:root{--bg:#111214;--card:#1c1d20;--text:#f2f2f4;--muted:#9a9aa1;--line:#2c2d31;--soft:#26272b}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:16px/1.4 -apple-system,system-ui,Segoe UI,Roboto,sans-serif}
main{max-width:480px;margin:0 auto;padding:12px 12px 48px}
.card{background:var(--card);border-radius:18px;padding:14px;margin:0 0 12px}
.row{display:flex;align-items:center;justify-content:space-between;gap:10px}
.muted{color:var(--muted)}.small{font-size:13px}.big{font-size:22px;font-weight:600}
.chip{font-size:13px;padding:5px 11px;border-radius:999px;background:var(--soft);color:var(--muted)}
.chip.ok{background:rgba(29,158,117,.15);color:var(--green)}.chip.bad{background:rgba(226,75,74,.15);color:var(--red)}
h2{font-size:14px;font-weight:600;color:var(--muted);margin:18px 4px 8px}
.est{color:var(--orange)}
/* power flow */
.flowgrid{display:grid;grid-template-columns:1fr 1fr;gap:10px}
.src{border-radius:14px;background:var(--soft);padding:12px;cursor:pointer;border:2px solid transparent}
.src.act{border-color:var(--green)}.src.on{border-color:var(--orange)}
.src .hd{display:flex;align-items:center;gap:8px;font-weight:600;font-size:15px;margin-bottom:6px}
.src .hd .ic{width:36px;height:36px;border-radius:50%;display:inline-flex;align-items:center;justify-content:center;background:var(--card);font-size:21px}
.src.act .hd .ic{background:var(--green);color:#fff}.src.on .hd .ic{background:var(--orange);color:#fff}
.vals div{font-size:17px;line-height:1.55;font-variant-numeric:tabular-nums;display:grid;grid-template-columns:1fr 1.1em 7ch 2.2em 1fr;align-items:baseline}
.vals span.ap{text-align:center;color:var(--orange)}
.vals span.n{text-align:right}
.vals span.n.e{color:var(--orange)}
.vals span.u{color:var(--muted);font-size:13px;padding-left:5px}
.src{text-align:center}.src .hd{justify-content:center}
.wire{height:28px;width:100%;display:block}
.wire path{fill:none;stroke:var(--line);stroke-width:3;stroke-linecap:round}
.wire path.on{stroke:var(--green);stroke-dasharray:6 8;animation:dash 1s linear infinite}
.wire path.out{stroke:var(--orange)}
@keyframes dash{to{stroke-dashoffset:-14}}
.bat{display:flex;align-items:center;justify-content:center;gap:18px;cursor:pointer;padding:4px 0}
.gauge{position:relative;width:220px;height:220px;flex:none}
.grp{font-size:12px;color:var(--muted);margin:0 2px 6px}
.sep{border:0;border-top:1px solid var(--line);margin:4px 0 10px}
.gauge .mid{position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center}
.gauge .pct{font-size:36px;font-weight:700;line-height:1}
/* controls */
.tgl{width:58px;height:34px;border-radius:17px;background:var(--line);position:relative;border:0;cursor:pointer;flex:none}
.tgl::after{content:"";position:absolute;left:4px;top:4px;width:26px;height:26px;border-radius:50%;background:#fff;transition:left .15s}
.tgl.on{background:var(--blue)}.tgl.on::after{left:28px}
.line{padding:12px 0;border-top:1px solid var(--line)}.line:first-child{border-top:0}
.ico{width:40px;height:40px;border-radius:12px;display:inline-flex;align-items:center;justify-content:center;background:rgba(239,159,39,.15);color:var(--orange);margin-right:12px;font-size:22px;flex:none}
.seg{display:grid;gap:6px;margin-top:8px}.seg button{border:0;border-radius:10px;padding:12px 0;background:var(--soft);color:var(--text);font:inherit;font-size:15px;cursor:pointer}
.seg button.sel{background:var(--blue);color:#fff}
select{font:inherit;font-size:16px;padding:8px 10px;border-radius:10px;border:1px solid var(--line);background:var(--card);color:var(--text)}
.grid2{display:grid;grid-template-columns:1fr 1fr;gap:10px}
.tile{background:var(--soft);border-radius:14px;padding:12px}
.pill{border:1px solid var(--line);background:var(--card);color:var(--text);border-radius:999px;padding:9px 14px;font:inherit;font-size:15px;cursor:pointer}
.pill.sel{border-color:var(--blue);background:var(--blue);color:#fff}
.pills{display:grid;grid-template-columns:1fr 1fr;gap:8px;margin-bottom:10px}
#ranges.pills{grid-template-columns:repeat(4,1fr)}
#ranges .pill{padding:9px 4px}
canvas{width:100%!important}
</style></head><body><main>

<div class="card row" style="padding:12px 14px">
  <div class="row"><img src="/eb3a.png?v=)HTML" EB3A_PNG_VER R"HTML(" alt="BLUETTI EB3A" width="60" height="60" style="object-fit:contain;flex:none;margin-right:12px">
    <div><div style="font-weight:600" id="model">Bluetti EB3A</div><div class="small muted" id="serial">–</div></div></div>
  <button id="bPower" title="Turn the EB3A off" aria-label="Turn the EB3A off" style="border:0;background:none;color:var(--red);font-size:30px;cursor:pointer;padding:4px 8px"><i class="ti ti-power"></i></button>
</div>
<div class="row" style="margin:0 4px 12px">
  <div class="small muted" id="clock">connecting…</div>
  <div style="display:flex;gap:6px"><span class="chip" id="cBle"><i class="ti ti-bluetooth"></i> BLE</span><span class="chip" id="cCloud"><i class="ti ti-cloud"></i> Tuya</span></div>
</div>

<div class="card">
  <div class="small muted" style="margin:0 2px 8px">Input</div>
  <div class="flowgrid">
    <div class="src" id="bSolar" data-m="solarIn"><div class="hd"><span class="ic"><i class="ti ti-solar-panel"></i></span>Solar</div>
      <div class="vals"><div id="sW">– <span class="u">W</span></div><div id="sV">– <span class="u">V</span></div><div id="sA">– <span class="u">A</span></div></div></div>
    <div class="src" id="bGrid" data-m="acIn"><div class="hd"><span class="ic"><i class="ti ti-building-factory-2"></i></span>Grid</div>
      <div class="vals"><div id="gW">– <span class="u">W</span></div><div id="gV">– <span class="u">V</span></div><div id="gA">– <span class="u">A</span></div></div></div>
  </div>
  <svg class="wire" viewBox="0 0 300 28" preserveAspectRatio="none"><path id="wS" d="M75 0 V10 Q75 18 85 18 H140 Q150 18 150 28"/><path id="wG" d="M225 0 V10 Q225 18 215 18 H160 Q150 18 150 28"/></svg>
  <div class="bat" data-m="battery" id="bBat">
    <div class="gauge">
      <svg viewBox="0 0 220 220" width="220" height="220">
        <circle cx="110" cy="110" r="96" fill="none" stroke="var(--line)" stroke-width="14" stroke-linecap="round" stroke-dasharray="452 603" transform="rotate(135 110 110)"/>
        <circle id="ring" cx="110" cy="110" r="96" fill="none" stroke="var(--green)" stroke-width="14" stroke-linecap="round" stroke-dasharray="0 603" transform="rotate(135 110 110)"/>
      </svg>
      <div class="mid">
        <i class="ti ti-battery-4" id="batIco" style="font-size:28px;color:var(--green)"></i>
        <div class="pct" id="soc">–</div>
        <div class="vals" style="text-align:center;margin-top:4px"><div id="bW" style="font-size:15px;line-height:1.35">– <span class="u">W</span></div><div id="bV" style="font-size:15px;line-height:1.35">– <span class="u">V</span></div><div id="bA" style="font-size:15px;line-height:1.35">– <span class="u">A</span></div></div>
      </div>
    </div>
  </div>
  <svg class="wire" viewBox="0 0 300 28" preserveAspectRatio="none"><path id="wD" d="M150 0 Q150 10 140 10 H85 Q75 10 75 18 V28"/><path id="wA" d="M150 0 Q150 10 160 10 H215 Q225 10 225 18 V28"/></svg>
  <div class="flowgrid">
    <div class="src" id="bDc" data-m="dcOut"><div class="hd"><span class="ic"><i class="ti ti-usb"></i></span>DC + USB</div>
      <div class="vals"><div id="dW">– <span class="u">W</span></div><div id="dV">– <span class="u">V</span></div><div id="dA">– <span class="u">A</span></div></div>
      <button class="tgl" id="tDc" data-key="dc" aria-label="DC and USB output on or off" style="margin-top:8px"></button></div>
    <div class="src" id="bAc" data-m="acOut"><div class="hd"><span class="ic"><i class="ti ti-plug"></i></span>AC</div>
      <div class="vals"><div id="aW">– <span class="u">W</span></div><div id="aV">– <span class="u">V</span></div><div id="aA">– <span class="u">A</span></div></div>
      <button class="tgl" id="tAc" data-key="ac" aria-label="AC output on or off" style="margin-top:8px"></button></div>
  </div>
  <div class="small muted" style="margin:6px 2px 0">Output</div>
  <div class="row" style="padding:10px 2px 0"><span class="small muted" id="srcTxt">–</span><span class="small" style="font-weight:600" id="timeTxt"></span></div>
</div>


<h2>Settings</h2>
<div class="card">
  <div class="row"><div class="row"><span class="ico" style="background:rgba(55,138,221,.15);color:var(--blue)"><i class="ti ti-bulb"></i></span>LED mode</div></div>
  <div class="seg" style="grid-template-columns:repeat(4,1fr)" id="segLight"><button data-v="off">Off</button><button data-v="low">Low</button><button data-v="high">High</button><button data-v="sos">SOS</button></div>
  <div class="line" style="margin-top:14px"><div class="row"><div class="row"><span class="ico" style="background:rgba(29,158,117,.15);color:var(--green)"><i class="ti ti-leaf"></i></span><div><div>ECO</div><div class="small muted">Turns off after</div></div></div>
    <div class="row"><select id="ecoTimer"><option>1h</option><option>2h</option><option>3h</option><option>4h</option></select><button class="tgl" id="tEco" data-key="eco"></button></div></div></div>
  <div class="line"><div class="row"><div class="row"><span class="ico" style="background:rgba(55,138,221,.15);color:var(--blue)"><i class="ti ti-bolt"></i></span>Charging mode</div></div>
    <div class="seg" style="grid-template-columns:repeat(3,1fr)" id="segCharge"><button data-v="standard">Standard</button><button data-v="silent">Silent</button><button data-v="turbo">Turbo</button></div></div>
  <div class="row line"><div class="row"><span class="ico"><i class="ti ti-arrow-big-up-lines"></i></span><div>Power lifting mode</div></div><button class="tgl" id="tLift" data-key="lifting"></button></div>
</div>

<h2 id="hTitle">History</h2>
<div class="card" id="history">
  <div id="metrics">
    <div class="grp">Input</div>
    <div class="pills"><button class="pill" data-m="solarIn">Solar</button><button class="pill" data-m="acIn">Grid</button></div>
    <hr class="sep">
    <div class="grp">Battery</div>
    <div class="pills"><button class="pill" data-m="soc">Battery %</button><button class="pill" data-m="battery">Battery flow</button></div>
    <hr class="sep">
    <div class="grp">Output</div>
    <div class="pills"><button class="pill" data-m="dcOut">DC + USB</button><button class="pill" data-m="acOut">AC</button></div>
    <hr class="sep">
  </div>
  <div class="pills" id="ranges"><button class="pill" data-r="today">Today</button><button class="pill" data-r="yesterday">Yesterday</button><button class="pill" data-r="7">7 days</button><button class="pill" data-r="30">30 days</button></div>
  <div class="grid2" id="sumTiles" style="margin-bottom:10px"></div>
  <div style="height:240px"><canvas id="chart"></canvas></div>
  <div class="small muted" id="histNote" style="margin-top:8px"></div>
</div>

<h2>Energy per day</h2>
<div class="card"><div style="height:220px"><canvas id="daily"></canvas></div></div>

<h2>Battery</h2>
<div class="card grid2">
  <div class="tile"><div class="small muted">Usable capacity</div><div class="big" id="capWh">–</div><div class="small muted">after a 10% drain on battery</div></div>
  <div class="tile"><div class="small muted">Health</div><div class="big" id="health">–</div><div class="small muted">of 268.8 Wh rated</div></div>
  <div class="tile"><div class="small muted">Pack voltage</div><div class="big" id="packV">–</div><div class="small muted" id="packNote"></div></div>
  <div class="tile"><div class="small muted">Firmware</div><div style="font-weight:600">ARM <span id="fwArm">–</span></div><div style="font-weight:600">DSP <span id="fwDsp">–</span></div></div>
</div>
<h2>Connection</h2>
<div class="card" id="netCard">
  <div class="row line"><span class="muted">Wi-Fi network</span><span id="nSsid">–</span></div>
  <div class="row line"><span class="muted">IP address</span><span id="nIp">–</span></div>
  <div class="row line"><span class="muted">Wi-Fi MAC</span><span id="nWmac" style="font-family:monospace">–</span></div>
  <div class="row line"><span class="muted">Wi-Fi strength</span><span id="nWrssi">–</span></div>
  <div class="row line"><span class="muted">Bluetooth strength (EB3A)</span><span id="nBrssi">–</span></div>
  <div class="row line"><span class="muted">EB3A Bluetooth MAC</span><span id="nEmac" style="font-family:monospace">–</span></div>
  <div class="row line"><span class="muted">ESP32 Bluetooth MAC</span><span id="nBmac" style="font-family:monospace">–</span></div>
</div>
<h2>Google Sheet</h2>
<div class="card">
  <div class="row"><span id="gsState" class="chip">–</span></div>
  <div class="small muted" id="gsInfo" style="margin:8px 2px">–</div>
  <input id="gsUrl" type="url" placeholder="https://script.google.com/macros/s/…/exec" style="width:100%;font:inherit;font-size:15px;padding:10px;border-radius:10px;border:1px solid var(--line);background:var(--card);color:var(--text)">
  <div class="pills" style="margin-top:10px"><button class="pill" id="gsSave">Save link</button><button class="pill" id="gsSend">Send now</button></div>
  <div class="small" id="gsMsg" style="color:var(--red)"></div>
</div>

<div class="small muted" style="margin:0 4px">Firmware updates: use “Firmware Update” in the BLUETTI app. Unplug the ESP32 first, because the EB3A allows only one Bluetooth connection.</div>
<div class="small muted" style="text-align:center;margin-top:12px"><span class="est">≈</span> = calculated or nominal, not measured by the EB3A</div>

</main>
<script src="https://cdnjs.cloudflare.com/ajax/libs/Chart.js/4.4.1/chart.umd.min.js"></script>
<script>
const $=id=>document.getElementById(id);
let S=null,metric='soc',range='today',chart=null,daily=null;const dayCache={};
const r0=v=>Math.round(v),f1=v=>(Math.round(v*10)/10).toFixed(1),f2=v=>(Math.round(v*100)/100).toFixed(2);
// 5 grid columns: spacer | ≈ | number (right-aligned) | unit | spacer, so ≈, decimals and units line up
const U=(val,unit,est)=>`<span></span><span class="ap">${est?'≈':''}</span><span class="n${est?' e':''}">${val}</span><span class="u">${unit}</span><span></span>`;
function hm(min){if(min==null||min<0)return'';const h=Math.floor(min/60),m=min%60;return h?`${h} h ${m} min`:`${m} min`}
function setTgl(el,on){el.classList.toggle('on',!!on)}
function setSeg(id,v){document.querySelectorAll('#'+id+' button').forEach(b=>b.classList.toggle('sel',b.dataset.v===v))}
async function send(key,value){try{await fetch('/api/set',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'key='+encodeURIComponent(key)+'&value='+encodeURIComponent(value)});setTimeout(poll,1500)}catch(e){}}
document.querySelectorAll('.tgl').forEach(b=>b.onclick=e=>{e.stopPropagation();const on=!b.classList.contains('on');setTgl(b,on);send(b.dataset.key,on?'on':'off')});
document.querySelectorAll('#segLight button').forEach(b=>b.onclick=()=>{setSeg('segLight',b.dataset.v);send('light',b.dataset.v)});
document.querySelectorAll('#segCharge button').forEach(b=>b.onclick=()=>{setSeg('segCharge',b.dataset.v);send('charge',b.dataset.v)});
$('ecoTimer').onchange=e=>send('ecoTimer',e.target.value);
$('bPower').onclick=()=>{if(confirm('Turn the EB3A off? All outputs stop, and Bluetooth stays off until you switch it on at the unit.'))send('powerOff','confirm')};
document.querySelectorAll('[data-m]').forEach(n=>n.onclick=()=>{metric=n.dataset.m;markSel();drawHistory();if(!n.classList.contains('pill'))$('hTitle').scrollIntoView({behavior:'smooth'})});
document.querySelectorAll('#ranges button').forEach(b=>b.onclick=()=>{range=b.dataset.r;markSel();drawHistory()});
function markSel(){document.querySelectorAll('#metrics button').forEach(b=>b.classList.toggle('sel',b.dataset.m===metric));document.querySelectorAll('#ranges button').forEach(b=>b.classList.toggle('sel',b.dataset.r===range))}
function batIcon(soc,charging){if(charging)return'ti-battery-charging';return soc>=88?'ti-battery-4':soc>=63?'ti-battery-3':soc>=38?'ti-battery-2':soc>=13?'ti-battery-1':'ti-battery'}

function sig(dbm){if(dbm==null)return'–';const q=dbm>=-55?'excellent':dbm>=-67?'good':dbm>=-75?'fair':'weak';return `${dbm} dBm (${q})`}
function renderNet(n){if(!n)return;$('nSsid').textContent=n.ssid||'–';$('nIp').textContent=n.ip||'–';$('nWmac').textContent=n.wifiMac||'–';
  $('nWrssi').textContent=sig(n.wifiRssi);$('nBrssi').textContent=n.bleRssi!=null?sig(n.bleRssi):'not connected';
  $('nEmac').textContent=(n.eb3aBtMac||'–').toUpperCase();$('nBmac').textContent=(n.espBtMac||'–').toUpperCase()}
function render(s){
  S=s;$('clock').textContent=s.time||'no time yet';renderNet(s.net);
  $('cBle').className='chip '+(s.ble?'ok':'bad');$('cCloud').className='chip '+(s.tuya?'ok':'bad');
  if(!s.valid){$('srcTxt').textContent=s.bleStatus||'waiting for EB3A';return}
  $('model').textContent='BLUETTI '+(s.model||'EB3A');
  const a=s.acIn,p=s.solarIn,ao=s.acOut,d=s.dcOut,b=s.battery;
  // two decimals everywhere so the decimal points line up (numbers are right-aligned, tabular digits)
  $('sW').innerHTML=U(f2(p.w),'W');$('sV').innerHTML=U(f2(p.v),'V');$('sA').innerHTML=U(f2(p.a),'A');
  $('gW').innerHTML=U(f2(a.w),'W');$('gV').innerHTML=U(f2(a.v),'V');$('gA').innerHTML=U(f2(a.a),'A');
  $('dW').innerHTML=U(f2(d.w),'W');$('dV').innerHTML=U(f2(d.v),'V',1);$('dA').innerHTML=U(f2(d.a),'A',1);
  $('aW').innerHTML=U(f2(ao.w),'W');$('aV').innerHTML=U(f2(ao.v),'V',1);$('aA').innerHTML=U(f2(ao.a),'A',1);
  $('bW').innerHTML=U((b.w>0?'+':'')+f2(b.w),'W',1);$('bV').innerHTML=U(f2(b.v),'V',!b.vMeasured);$('bA').innerHTML=U(f2(b.a),'A',1);
  $('soc').innerHTML=s.soc+'<span style="font-size:16px">%</span>';
  const col=s.soc<20?'var(--red)':(s.soc<50?'var(--orange)':'var(--green)');
  $('ring').setAttribute('stroke-dasharray',(452*s.soc/100).toFixed(1)+' 603');$('ring').style.stroke=col;
  $('batIco').className='ti '+batIcon(s.soc,b.w>5);$('batIco').style.color=col;
  // like the BLUETTI app: inputs green when active (grid: when mains present), outputs orange when switched on
  $('bSolar').className='src'+(p.w>0?' act':'');$('bGrid').className='src'+(s.grid?' act':'');
  $('bDc').className='src'+(d.on?' on':'');$('bAc').className='src'+(ao.on?' on':'');
  $('wS').setAttribute('class',p.w>0?'on':'');$('wG').setAttribute('class',a.w>0?'on':'');
  $('wD').setAttribute('class',d.w>0?'on out':'');$('wA').setAttribute('class',ao.w>0?'on out':'');
  if(s.serial)$('serial').textContent=s.serial;
  $('srcTxt').innerHTML=s.grid?'<i class="ti ti-plug-connected"></i> On grid power (UPS ready)':'<i class="ti ti-battery"></i> Running on battery';
  $('timeTxt').textContent=b.minutesToFull>0?('Full in '+hm(b.minutesToFull)):(b.minutesRemaining>0?('Lasts '+hm(b.minutesRemaining)):(s.soc>=100?'Full':''));
  setTgl($('tDc'),d.on);setTgl($('tAc'),ao.on);
  const c=s.controls||{};setSeg('segLight',c.light);setSeg('segCharge',c.charge);setTgl($('tEco'),c.eco);setTgl($('tLift'),c.lifting);
  if(c.ecoTimer&&document.activeElement!==$('ecoTimer'))$('ecoTimer').value=c.ecoTimer;
  $('capWh').textContent=b.capacityWh?b.capacityWh+' Wh':'–';$('health').textContent=b.healthPct?b.healthPct+' %':'–';
  $('packV').innerHTML=(b.vMeasured?'':'<span class="est">≈</span>')+f1(b.v)+' V';$('packNote').textContent=b.vMeasured?'measured':'nominal (not reported)';
  $('fwArm').textContent=s.fw.arm;$('fwDsp').textContent=s.fw.dsp;
}
async function poll(){try{const r=await fetch('/api/state',{cache:'no-store'});render(await r.json())}catch(e){$('clock').textContent='offline'}}

// ---- history: 16-byte little-endian records per minute, one file per day
function ymd(d){return d.getFullYear()*10000+(d.getMonth()+1)*100+d.getDate()}
function dayStart(n){const y=Math.floor(n/10000),m=Math.floor(n/100)%100,d=n%100;return new Date(y,m-1,d).getTime()}
async function loadDay(n,force){
  if(dayCache[n]&&!force)return dayCache[n];
  const r=await fetch('/api/history?day='+n,{cache:'no-store'});const buf=await r.arrayBuffer();const dv=new DataView(buf);const t0=dayStart(n);const out=[];
  for(let o=0;o+16<=buf.byteLength;o+=16){out.push({t:t0+dv.getUint16(o,true)*60000,soc:dv.getUint8(o+2),flags:dv.getUint8(o+3),acIn:dv.getUint16(o+4,true),solarIn:dv.getUint16(o+6,true),acOut:dv.getUint16(o+8,true),dcOut:dv.getUint16(o+10,true),acV:dv.getUint16(o+12,true)/10,dcV:dv.getUint16(o+14,true)/100})}
  dayCache[n]=out;return out}
function daysFor(r){const now=new Date(),list=[];const n=r==='today'||r==='yesterday'?1:+r;const start=r==='yesterday'?1:0;for(let i=start;i<start+n;i++){const d=new Date(now);d.setDate(now.getDate()-i);list.push(ymd(d))}return list.reverse()}
function bucket(rows,max){if(rows.length<=max)return rows;const k=Math.ceil(rows.length/max),out=[];for(let i=0;i<rows.length;i+=k){const g=rows.slice(i,i+k),o={t:g[0].t};for(const key of['soc','acIn','solarIn','acOut','dcOut','acV','dcV'])o[key]=g.reduce((s,x)=>s+x[key],0)/g.length;o.flags=g[0].flags;out.push(o)}return out}
const css=v=>getComputedStyle(document.documentElement).getPropertyValue(v).trim();
const DEF={
  soc:{title:'Battery %',sets:[['Battery %',r=>r.soc,'--orange','y']],y:{min:0,max:100,unit:'%'}},
  acIn:{title:'Grid input',sets:[['W',r=>r.acIn,'--green','y'],['V',r=>r.acV,'--blue','y1'],['A',r=>r.acV>50?r.acIn/r.acV:0,'--orange','y2']],y:{unit:'W'},y1:'V'},
  solarIn:{title:'Solar input',sets:[['W',r=>r.solarIn,'--green','y'],['V',r=>r.dcV,'--blue','y1'],['A',r=>r.dcV>1?r.solarIn/r.dcV:0,'--orange','y2']],y:{unit:'W'},y1:'V'},
  acOut:{title:'AC output',sets:[['W',r=>r.acOut,'--green','y'],['≈A (230 V)',r=>r.acOut/230,'--orange','y2']],y:{unit:'W'}},
  dcOut:{title:'DC + USB output',sets:[['W',r=>r.dcOut,'--green','y'],['≈A (12 V)',r=>r.dcOut/12,'--orange','y2']],y:{unit:'W'}},
  battery:{title:'Battery flow',sets:[['Net W (+ charging)',r=>r.acIn+r.solarIn-r.acOut-r.dcOut,'--green','y'],['Battery %',r=>r.soc,'--orange','y1']],y:{unit:'W'},y1:'%'}
};
function sumTiles(rows){
  const wh=k=>Math.round(rows.reduce((s,r)=>s+r[k],0)/60);
  const T=(l,v)=>`<div class="tile"><div class="small muted">${l}</div><div style="font-weight:600">${v}</div></div>`;
  if(!rows.length)return T('No data','for this period');
  const mins=k=>Math.min(...rows.map(r=>r[k])),maxs=k=>Math.max(...rows.map(r=>r[k]));
  const avgOn=k=>{const on=rows.filter(r=>r[k]>0);return Math.round(on.reduce((s,r)=>s+r[k],0)/Math.max(1,on.length))};
  switch(metric){
    case'soc':return T('Lowest',mins('soc')+' %')+T('Highest',maxs('soc')+' %')+T('On battery',hm(rows.filter(r=>!(r.flags&1)).length)||'0 min')+T('Samples',rows.length);
    case'acIn':{const v=rows.filter(r=>r.acV>50).map(r=>r.acV);return T('Energy in',wh('acIn')+' Wh')+T('Peak',maxs('acIn')+' W')+T('Voltage min / max',v.length?`${Math.round(Math.min(...v))} / ${Math.round(Math.max(...v))} V`:'no grid')+T('Grid off',hm(rows.filter(r=>!(r.flags&1)).length)||'0 min')}
    case'solarIn':return T('Energy in',wh('solarIn')+' Wh')+T('Peak',maxs('solarIn')+' W')+T('Max voltage',f1(maxs('dcV'))+' V')+T('Producing',hm(rows.filter(r=>r.solarIn>0).length)||'0 min');
    case'acOut':return T('Energy used',wh('acOut')+' Wh')+T('Peak',maxs('acOut')+' W')+T('AC on',hm(rows.filter(r=>r.flags&2).length)||'0 min')+T('Average when used',avgOn('acOut')+' W');
    case'dcOut':return T('Energy used',wh('dcOut')+' Wh')+T('Peak',maxs('dcOut')+' W')+T('DC on',hm(rows.filter(r=>r.flags&4).length)||'0 min')+T('Average when used',avgOn('dcOut')+' W');
    default:{const ins=wh('acIn')+wh('solarIn'),outs=wh('acOut')+wh('dcOut');return T('Energy in',ins+' Wh')+T('Energy out',outs+' Wh')+T('Battery start → end',rows[0].soc+' → '+rows[rows.length-1].soc+' %')+T('On battery',hm(rows.filter(r=>!(r.flags&1)).length)||'0 min')}
  }
}
async function drawHistory(){
  if(!window.Chart)return;
  const days=daysFor(range),today=ymd(new Date());let rows=[];
  for(const d of days)rows=rows.concat(await loadDay(d,d===today));
  $('sumTiles').innerHTML=sumTiles(rows);
  const pts=bucket(rows,range==='today'||range==='yesterday'?1440:500);const def=DEF[metric];
  $('hTitle').textContent='History · '+def.title;
  $('histNote').textContent=rows.length?`${rows.length} one-minute samples`+(pts.length<rows.length?`, averaged to ${pts.length} points`:''):'No samples stored for this period yet. The ESP32 records one sample per minute.';
  const multi=days.length>1,grid=css('--line'),muted=css('--muted');
  const ds=def.sets.map(([label,fn,col,ax])=>({label,data:pts.map(r=>({x:r.t,y:Math.round(fn(r)*100)/100})),borderColor:css(col),backgroundColor:css(col),yAxisID:ax,pointRadius:0,borderWidth:2,tension:.2}));
  const scales={x:{type:'linear',ticks:{color:muted,maxTicksLimit:6,callback:v=>{const d=new Date(v);return multi?`${d.getDate()}/${d.getMonth()+1}`:d.toTimeString().slice(0,5)}},grid:{color:grid}},
    y:{position:'left',ticks:{color:muted},grid:{color:grid},title:{display:true,text:def.y.unit,color:muted},min:def.y.min,max:def.y.max}};
  if(def.sets.some(s=>s[3]==='y1'))scales.y1={position:'right',ticks:{color:muted},grid:{display:false},title:{display:true,text:def.y1,color:muted}};
  if(def.sets.some(s=>s[3]==='y2'))scales.y2={display:false};
  if(chart)chart.destroy();
  chart=new Chart($('chart'),{type:'line',data:{datasets:ds},options:{responsive:true,maintainAspectRatio:false,animation:false,interaction:{mode:'index',intersect:false},scales,
    plugins:{legend:{labels:{color:muted,boxWidth:12,font:{size:13}}},tooltip:{callbacks:{title:it=>new Date(it[0].parsed.x).toLocaleString()}}}}});
}
async function drawDaily(){
  if(!window.Chart)return;
  const days=daysFor('30').slice(-14),today=ymd(new Date()),labels=[],aIn=[],sIn=[],out=[];
  for(const d of days){const rows=await loadDay(d,d===today);if(!rows.length)continue;const s=k=>Math.round(rows.reduce((t,r)=>t+r[k],0)/60);
    labels.push(`${d%100}/${Math.floor(d/100)%100}`);aIn.push(s('acIn'));sIn.push(s('solarIn'));out.push(-(s('acOut')+s('dcOut')))}
  const muted=css('--muted'),grid=css('--line');if(daily)daily.destroy();
  daily=new Chart($('daily'),{type:'bar',data:{labels,datasets:[{label:'Grid in Wh',data:aIn,backgroundColor:css('--blue'),stack:'s'},{label:'Solar in Wh',data:sIn,backgroundColor:css('--orange'),stack:'s'},{label:'Used Wh',data:out,backgroundColor:css('--green'),stack:'s'}]},
    options:{responsive:true,maintainAspectRatio:false,animation:false,scales:{x:{stacked:true,ticks:{color:muted},grid:{display:false}},y:{stacked:true,ticks:{color:muted},grid:{color:grid}}},plugins:{legend:{labels:{color:muted,boxWidth:12,font:{size:13}}}}}});
}
function renderSheet(g){
  $('gsState').className='chip '+(g.linked?(String(g.last).startsWith('ok')?'ok':(g.sent?'ok':'')):'bad');
  $('gsState').textContent=g.linked?'Linked':'Not linked';
  $('gsInfo').textContent=g.linked?`Last upload: ${g.lastTime||'–'} · ${g.last} · ${g.sent} rows sent · ${g.queued} waiting`+(g.dropped?` · ${g.dropped} dropped`:''):'Paste the web app link of the uploader script to send one row per minute to your sheet.';
  if(document.activeElement!==$('gsUrl'))$('gsUrl').value=g.url||'';
}
async function sheet(body){try{const r=await fetch('/api/gsheet',body?{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body}:{cache:'no-store'});const j=await r.json();$('gsMsg').textContent=j.error||'';renderSheet(j)}catch(e){}}
$('gsSave').onclick=()=>sheet('url='+encodeURIComponent($('gsUrl').value.trim()));
$('gsSend').onclick=()=>{$('gsMsg').textContent='';sheet('action=send');setTimeout(()=>sheet(),8000)};
sheet();setInterval(()=>sheet(),30000);
markSel();poll();setInterval(poll,3000);
window.addEventListener('load',()=>{if(window.Chart){drawHistory();drawDaily();setInterval(()=>{drawHistory();drawDaily()},60000)}else{$('histNote').textContent='Charts need internet access to load Chart.js.'}});
</script></body></html>)HTML";
