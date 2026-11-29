// The one page served by the board at http://192.168.4.1/  (kept deliberately simple)
#pragma once
#include <pgmspace.h>

static const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Fall monitor</title>
<style>
:root{color-scheme:dark}
body{font-family:sans-serif;margin:0;padding:10px;background:#0f0f10;color:#e8e8e8;max-width:520px}
h2{margin:6px 0}
.card{background:#1c1c1f;border-radius:8px;padding:10px;margin:8px 0;box-shadow:0 1px 3px #000}
#st{font-size:26px;font-weight:bold}
.warn{background:#4a3b0a}.bad{background:#5c2020}
button{font-size:16px;padding:10px 14px;margin:3px;border-radius:6px;border:1px solid #555;background:#2c2c30;color:#eee}
button.main{background:#2b6cb0;color:#fff;border:0}
select,input{font-size:16px;padding:6px;margin:3px;background:#2c2c30;color:#eee;border:1px solid #555}
small{color:#aaa}
a.btn{display:inline-block;font-size:16px;padding:10px 14px;margin:3px;border-radius:6px;background:#2b6cb0;color:#fff;text-decoration:none}
canvas{width:100%;background:#151517;border:1px solid #444}
</style></head><body>
<h2>Fall monitor</h2>
<div class="card" id="top"><div id="st">...</div><div id="info"><small>connecting</small></div></div>

<div class="card warn" id="stat" style="display:none">
 <b>Stationary: start a break?</b> <span id="gl"></span> s left<br>
 <button class="main" onclick="brk(5)">Break 5 min</button>
 <button class="main" onclick="brk(15)">15 min</button>
 <button class="main" onclick="brk(30)">30 min</button>
</div>
<div class="card">
 <b>Phone alarm</b><br>
 <button onclick="post('/alarm/test')">Trigger alarm</button><br>
 <small>Sends a test alert; the phone (Tasker) should play the alarm sound within a few seconds.</small>
</div>
<div class="card" id="mvb" style="display:none">
 <b>Take a break</b> (the stationary timer and the overdue clock pause)<br>
 <button onclick="brk(5)">5 min</button>
 <button onclick="brk(15)">15 min</button>
 <button onclick="brk(30)">30 min</button>
</div>
<div class="card warn" id="brk" style="display:none">
 <b>On a break</b> <span id="bl"></span> s left<br><button class="main" onclick="post('/break/end')">End break</button>
</div>
<div class="card bad" id="od" style="display:none">
 <b>Overdue: are you OK?</b> <span id="ol"></span> s left<br>
 <button class="main" onclick="post('/overdue/answer?ok=1')">I'm OK</button>
 <button onclick="post('/overdue/answer?help=1')">Need help</button>
</div>
<div class="card bad" id="fc" style="display:none">
 <b>Fall detected: alert in <span id="fcl"></span> s</b><br>
 <button class="main" onclick="post('/fall/cancel')">I'm OK, cancel</button>
</div>
<div class="card bad" id="al" style="display:none"></div>

<div class="card">
 <b>Trip</b><br>
 <input id="rs" type="search" placeholder="Search routes (name or number)" oninput="fill()" style="width:92%"><br>
 <select id="rt" style="width:92%" onchange="navSet()"></select><br>
 <small id="rc"></small><br>
 <select id="md"><option value="hike">Hiking</option><option value="bike">Bike</option></select><br>
 <div id="nvbox" style="display:none">
  <select id="nm"><option value="driving">Drive</option><option value="walking">Walk</option><option value="bicycling">Bike</option><option value="transit">Transit</option></select>
  <a id="nv" class="btn" target="_blank" rel="noopener" href="#" onclick="return nvgo()">Navigate to start</a><br>
  <small>Opens Google Maps to the first point of the route and turns the board Wi-Fi off for 45 min. Press BOOT on the board to bring it back.</small>
 </div>
 <button class="main" onclick="start()">Start</button>
 <button onclick="post('/route/stop')">Stop trip</button>
</div>

<div class="card"><b>Map</b><br><canvas id="cv" width="320" height="260"></canvas></div>

<div class="card">
 <b>Upload a route file (.rte)</b><br>
 <input type="file" id="fl"><button onclick="up()">Upload</button> <small id="um"></small>
</div>

<div class="card">
 <b>Log</b> <small id="lg"></small><br>
 <small>Mark the log while testing:</small><br>
 <button onclick="mk('fall staged')">Staged fall</button>
 <button onclick="mk('walking')">Walking</button>
 <button onclick="mk('standing still')">Still</button>
 <button onclick="mk('left route on purpose')">Left route</button>
 <button onclick="mk('back on route')">Back</button><br>
 <a href="/log.csv" download>Download log</a> | <a href="/events.csv" download>Download events</a><br>
 <button onclick="if(confirm('Delete both logs?'))post('/log/clear')">Clear logs</button>
</div>

<div class="card">
 <b>Setup</b><br>
 <button onclick="if(confirm('Reset first-connection flag?'))post('/reset')">Reset</button>
 <div><small id="cfg"></small></div>
</div>

<script>
var S=null,rid=-1,pts=null;
function $(i){return document.getElementById(i)}
function post(u){return fetch(u,{method:'POST'}).then(r=>r.text()).then(t=>{poll();return t})}
function brk(m){post('/break?minutes='+m)}
function mk(n){post('/mark?n='+encodeURIComponent(n))}
function start(){post('/route/start?id='+$('rt').value+'&mode='+$('md').value)}
function up(){var f=$('fl').files[0];if(!f){$('um').textContent='choose a file';return}
 var d=new FormData();d.append('f',f,f.name);
 fetch('/route/upload',{method:'POST',body:d}).then(r=>r.json()).then(j=>{$('um').textContent=j.ok?('saved: '+j.name):('error: '+j.err);poll()}).catch(e=>$('um').textContent='failed')}
var R=[],RK='',NV='';
function navSet(){
 var id=$('rt').value;
 if(id=='0'||!id){NV='';$('nvbox').style.display='none';return}
 if(NV==id)return;
 NV=id;$('nvbox').style.display='none';
 fetch('/route/points?id='+id).then(r=>r.json()).then(j=>{
  if(NV!=id||!j.p||!j.p.length)return;
  $('nv').dataset.ll=j.p[0][0]+','+j.p[0][1];$('nvbox').style.display='block';setNav()})
}
function setNav(){var ll=$('nv').dataset.ll;if(ll)$('nv').href='https://www.google.com/maps/dir/?api=1&destination='+ll+'&travelmode='+$('nm').value}
function nvgo(){
 if(!$('nv').dataset.ll)return false;setNav();
 if(!confirm('Open Google Maps and turn the board Wi-Fi off for 45 minutes?\nPress BOOT on the board to bring it back. Alerts and fall countdowns switch it on by themselves.'))return false;
 fetch('/ap/travel?min=45',{method:'POST'});return true}
function norm(t){return String(t).toLowerCase().normalize('NFD').replace(/[\u0300-\u036f]/g,'')}
function fill(){
 var sel=$('rt'),old=sel.value,q=norm($('rs').value).split(' ').filter(w=>w);
 var m=R.filter(r=>{var n=norm(r.name)+' '+r.id;return q.every(w=>n.indexOf(w)>=0)});
 m.sort((a,b)=>norm(a.name)<norm(b.name)?-1:1);
 var h='<option value="0">No route (monitor only)</option>';
 m.forEach(r=>h+='<option value="'+r.id+'">'+r.name+' (#'+r.id+')</option>');
 sel.innerHTML=h;sel.size=q.length?Math.min(m.length+1,7):1;
 if(old&&sel.querySelector('option[value="'+old+'"]'))sel.value=old;
 else if(q.length&&m.length)sel.value=m[0].id;
 navSet();
 $('rc').textContent=R.length?(q.length?m.length+' of '+R.length+' routes':R.length+' routes'):'no routes on the board yet';
}
function show(i,v){$(i).style.display=v?'block':'none'}
function fmt(s){s=Math.max(0,s|0);var h=(s/3600)|0,m=((s%3600)/60)|0;return h+'h '+m+'m'}
function draw(){
 var c=$('cv'),x=c.getContext('2d');x.clearRect(0,0,c.width,c.height);
 if(!pts||!pts.length)return;
 var la=pts.map(p=>p[0]),lo=pts.map(p=>p[1]);
 if(S&&S.fix){la.push(S.lat);lo.push(S.lon)}
 var a0=Math.min(...la),a1=Math.max(...la),o0=Math.min(...lo),o1=Math.max(...lo);
 var k=Math.cos((a0+a1)/2*Math.PI/180),w=(o1-o0)*k||1e-5,h=(a1-a0)||1e-5,sc=Math.min((c.width-20)/w,(c.height-20)/h);
 function X(o){return 10+(o-o0)*k*sc}function Y(a){return c.height-10-(a-a0)*sc}
 x.strokeStyle='#4da3ff';x.lineWidth=3;x.beginPath();
 pts.forEach((p,i)=>{i?x.lineTo(X(p[1]),Y(p[0])):x.moveTo(X(p[1]),Y(p[0]))});x.stroke();
 if(S&&S.fix){var px=X(S.lon),py=Y(S.lat);x.fillStyle='#d33';x.beginPath();
  if(S.hdg>=0){var a=S.hdg*Math.PI/180;
   x.moveTo(px+12*Math.sin(a),py-12*Math.cos(a));x.lineTo(px+8*Math.sin(a+2.5),py-8*Math.cos(a+2.5));x.lineTo(px+8*Math.sin(a-2.5),py-8*Math.cos(a-2.5));x.closePath()}
  else x.arc(px,py,6,0,7);
  x.fill()}
 x.fillStyle='#888';x.font='12px sans-serif';x.fillText('N \u2191',c.width-30,14)
}
function poll(){
 fetch('/status').then(r=>r.json()).then(s=>{
  S=s;
  $('st').textContent=s.state+(s.fallcand?' (checking)':'');
  var t='GPS: '+(s.fix?('fix, '+s.spd.toFixed(1)+' m/s'+(s.hdg>=0?(', heading '+s.hdg+'\u00b0'):'')):'no fix')+' | classifier p='+s.p.toFixed(2)+' ('+s.inv+' us)';
  if(s.trip){t+='<br>Active '+fmt(s.elapsed)+(s.est?(' of about '+fmt(s.est)):'');
   if(s.total>0)t+='<br>Route '+s.route+': '+(s.along|0)+' / '+(s.total|0)+' m'+(s.dist>=0?(', '+(s.dist|0)+' m from line'):'')+(s.off?' <b>OFF ROUTE</b>':'')}
  if(s.falllast&&s.falllast!='none')t+='<br>Last fall flag: '+s.falllast;
  $('info').innerHTML='<small>'+t+'</small>';
  $('top').className='card'+(s.state=='STATIONARY'||s.state=='BREAK'?' warn':s.state=='OVERDUE'?' bad':'');
  show('stat',s.state=='STATIONARY');$('gl').textContent=s.grace;
  show('mvb',s.state=='MONITORING');
  show('brk',s.state=='BREAK');$('bl').textContent=s.break;
  show('fc',s.fallcd>0);$('fcl').textContent=s.fallcd;
  show('od',s.state=='OVERDUE');$('ol').textContent=s.od;
  if(s.alert){show('al',1);$('al').innerHTML='<b>Last alert #'+s.alert.id+':</b> '+s.alert.text}else show('al',0);
  if(JSON.stringify(s.routes)!=RK){RK=JSON.stringify(s.routes);R=s.routes;fill()}
  $('lg').textContent='('+s.logkb+' KB) build '+s.build;
  $('cfg').textContent='timers: still '+s.cfg.still+' s, grace '+s.cfg.grace+' s, corridor '+s.cfg.corridor+' m, Wi-Fi '+s.ap;
  if(s.trip&&s.rid!=rid){rid=s.rid;pts=null;if(rid>0)fetch('/route/points?id='+rid).then(r=>r.json()).then(j=>{pts=j.p;draw()})}
  if(!s.trip&&rid!=-1){rid=-1;pts=null}
  draw();
 }).catch(e=>{$('st').textContent='no connection'})
}
setInterval(poll,1000);poll();
</script></body></html>)HTML";
