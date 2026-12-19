// Fill out your copyright notice in the Description page of Project Settings.

#include "CNCompanionPage.h"

// The phone page is embedded in the binary so packaging needs no extra non-asset files.
// Plain HTML/CSS/JS, ASCII only. Split into chunks because MSVC limits a single string literal to ~16 KB.
// Contract with UCNCompanionSubsystem (all with ?code=<pairing code>):
//   GET /state?since=<seq>, POST /input?digit=1-4, POST /rotate?x=&y=,
//   GET /map (target pickers), POST /ability?name=&target=&arg= (Whisper Ops abilities, counter-hack, abort).

namespace
{
	const ANSICHAR* const PageChunks[] =
	{
R"CNHTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no">
<meta name="theme-color" content="#0b0b0a">
<title>MINISTRY RELAY // COLD NEON: BREACH</title>
<style>
:root{--bg:#0b0b0a;--panel:#141412;--ink:#e9e4d6;--ash:#9a958a;--dim:#3b3934;--line:#26251f;--red:#b3241c}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html,body{margin:0;height:100%;background:var(--bg);color:var(--ink);font-family:"Courier New","Courier","Nimbus Mono PS",monospace;overflow:hidden;touch-action:manipulation;user-select:none;-webkit-user-select:none}
body:before{content:"";position:fixed;inset:0;pointer-events:none;z-index:50;opacity:.16;mix-blend-mode:overlay;background-image:url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='160' height='160'%3E%3Cfilter id='n'%3E%3CfeTurbulence type='fractalNoise' baseFrequency='.9' numOctaves='2' stitchTiles='stitch'/%3E%3CfeColorMatrix values='0 0 0 0 1 0 0 0 0 1 0 0 0 0 1 0 0 0 1 0'/%3E%3C/filter%3E%3Crect width='160' height='160' filter='url(%23n)'/%3E%3C/svg%3E");animation:grain .9s steps(4) infinite}
body:after{content:"";position:fixed;inset:0;pointer-events:none;z-index:49;background:radial-gradient(ellipse at 50% 45%,transparent 45%,rgba(0,0,0,.78) 100%),repeating-linear-gradient(0deg,rgba(0,0,0,.22) 0 1px,transparent 1px 3px)}
@keyframes grain{0%{transform:translate(0,0)}25%{transform:translate(-12px,8px)}50%{transform:translate(9px,-11px)}75%{transform:translate(-6px,-4px)}}
#app{display:flex;flex-direction:column;height:100%;padding:14px 16px 12px;max-width:560px;margin:0 auto}
header{display:flex;justify-content:space-between;align-items:baseline;font-size:11px;letter-spacing:.22em;color:var(--ash);border-bottom:1px solid var(--dim);padding-bottom:8px}
header b{color:var(--ink);font-weight:700}
#link{font-size:11px;color:var(--dim)}
#link.on{color:var(--ink)}
#link.on:before{content:"\25CF  ";color:var(--red);animation:rec 1.6s steps(1) infinite}
@keyframes rec{50%{opacity:0}}
.screen{display:none;flex:1;flex-direction:column;justify-content:center;gap:16px}
.screen.show{display:flex}
h1{margin:0;font-size:24px;letter-spacing:.16em;color:var(--ink);text-align:center;font-weight:700}
.sub{text-align:center;font-size:12px;letter-spacing:.14em;color:var(--ash);line-height:1.6}
.stamp{align-self:center;border:2px solid var(--red);color:var(--red);padding:4px 10px;font-size:12px;letter-spacing:.3em;font-weight:700;transform:rotate(-4deg);opacity:.85}
#code{width:100%;font:inherit;font-size:44px;font-weight:700;letter-spacing:.5em;text-align:center;padding:14px 0 14px .5em;background:var(--panel);color:var(--ink);border:0;border-bottom:2px solid var(--ink);border-radius:0;outline:none}
button{font:inherit;font-weight:700;cursor:pointer;border-radius:0;border:1px solid var(--ink);background:transparent;color:var(--ink);letter-spacing:.2em}
#pairBtn{font-size:18px;padding:14px}
#pairErr{color:var(--red);text-align:center;min-height:1.2em;font-size:13px;letter-spacing:.2em}
.bpm{display:flex;align-items:center;gap:10px;font-size:12px;letter-spacing:.15em;color:var(--ash)}
.bar{position:relative;flex:1;height:8px;background:var(--panel);border:1px solid var(--dim);overflow:hidden}
#bpmFill{height:100%;width:0;background:var(--ash);transition:width .2s,background .2s}
#bpmFill.hot{background:var(--red)}
#bpmMark{position:absolute;top:-2px;bottom:-2px;width:2px;background:var(--red)}
#bpmVal{width:64px;text-align:right;color:var(--ink);font-weight:700}
#bpmVal.hot{color:var(--red);animation:rec .5s steps(1) infinite}
#title{text-align:center;font-size:14px;letter-spacing:.24em;color:var(--ink);font-weight:700}
#title:before,#title:after{content:" \2014 ";color:var(--dim)}
#hint{text-align:center;font-size:11px;letter-spacing:.14em;color:var(--ash);min-height:1.3em}
#hint.warn{color:var(--red);font-weight:700}
#chips{display:flex;justify-content:center;gap:8px;flex-wrap:wrap}
.chip{width:42px;height:42px;display:flex;align-items:center;justify-content:center;border:1px solid var(--dim);font-size:20px;color:var(--dim);font-weight:700}
.chip.done{border-color:var(--ash);color:var(--bg);background:var(--ash)}
.chip.cur{border-color:var(--ink);color:var(--ink)}
#pad{display:grid;grid-template-columns:1fr 1fr;gap:12px}
#pad button{font-size:44px;padding:22px 0}
#pad button:active,#pairBtn:active{background:var(--ink);color:var(--bg)}
#board{width:100%;aspect-ratio:1/1;max-height:62vh;display:block;margin:0 auto}
.tile rect.bg{fill:#121210;stroke:var(--line);stroke-width:2}
.wire{transition:transform .12s ease-out;transform-box:fill-box;transform-origin:50% 50%}
.wire rect{fill:none;stroke:none}
.wire line,.wire path{stroke:var(--dim);stroke-width:12;stroke-linecap:square;fill:none}
.wire circle{fill:var(--dim)}
.tile.pow rect.bg{fill:#1a1916}
.tile.pow .wire line,.tile.pow .wire path{stroke:var(--ink);filter:drop-shadow(0 0 4px rgba(233,228,214,.45))}
.tile.pow .wire circle{fill:var(--ink)}
.ice rect.bg{fill:#000;stroke:var(--red);stroke-dasharray:6 5}
.ice rect.bar{fill:var(--ink);opacity:.9}
.ice text{fill:var(--red);font-size:15px;font-weight:700;letter-spacing:2px;font-family:inherit}
svg.trace .ice rect.bg{animation:icep .45s steps(1) infinite}
@keyframes icep{50%{fill:#3a0b08}}
.port{fill:var(--dim)}
.port.src{fill:var(--ink)}
.port.lit{fill:var(--ink);filter:drop-shadow(0 0 6px rgba(233,228,214,.7))}
svg.shake{animation:shk .25s}
@keyframes shk{20%{transform:translate(-6px,2px)}40%{transform:translate(5px,-3px)}60%{transform:translate(-4px,1px)}80%{transform:translate(3px,0)}}
#flash{position:fixed;inset:0;background:var(--red);opacity:0;pointer-events:none;z-index:40;transition:opacity .4s}
#flash.on{opacity:.35;transition:none}
#result{position:fixed;inset:0;display:none;align-items:center;justify-content:center;flex-direction:column;gap:14px;background:rgba(8,8,7,.94);z-index:45}
#result.show{display:flex}
#result h1{border:3px solid currentColor;padding:8px 16px;transform:rotate(-3deg)}
#result h1.ok{color:var(--ink)}
#result h1.bad{color:var(--red)}
#lost{display:none;text-align:center;color:var(--red);font-size:12px;letter-spacing:.15em;padding-top:6px}
#lost.show{display:block}
#sIdle{justify-content:flex-start;gap:12px;padding-top:12px}
#linkState{text-align:center;font-size:11px;letter-spacing:.28em;color:var(--ash)}
#linkState b{color:var(--ink)}
.row{display:flex;align-items:center;gap:10px;font-size:12px;letter-spacing:.15em;color:var(--ash)}
#trFill{height:100%;width:0;background:var(--ash);transition:width .3s,background .3s}
#trFill.hot{background:var(--red)}
#trVal{width:44px;text-align:right;color:var(--ink);font-weight:700}
#trVal.hot{color:var(--red)}
#abil{display:flex;flex-direction:column;gap:8px}
.ab{display:flex;justify-content:space-between;align-items:center;padding:14px 12px;font-size:15px;text-align:left}
.ab small{font-size:11px;color:var(--ash);letter-spacing:.12em;font-weight:400}
.ab:disabled{border-color:var(--dim);color:var(--dim)}
.ab:disabled small{color:var(--dim)}
.ab:active:not(:disabled),.pi:active,#pickCancel:active{background:var(--ink);color:var(--bg)}
#pick{display:none;flex-direction:column;gap:8px}
#pick.show{display:flex}
#pickTitle{font-size:13px;letter-spacing:.2em;color:var(--ink);text-align:center;font-weight:700}
#pickList{display:flex;flex-direction:column;gap:6px;max-height:42vh;overflow-y:auto}
.pi{display:flex;justify-content:space-between;padding:12px;font-size:13px;text-align:left;letter-spacing:.12em}
.pi small{color:var(--ash);font-weight:400}
.pi.hot{border-color:var(--red);color:var(--red)}
#pickCancel{padding:10px;font-size:12px;border-color:var(--dim);color:var(--ash)}
#noOps{display:none}
#feed{margin-top:auto;font-size:11px;letter-spacing:.1em;color:var(--dim);line-height:1.75;border-top:1px solid var(--line);padding-top:8px;min-height:6.2em}
#feed div:first-child{color:var(--ash)}
#feed div.warn{color:var(--red)}
#abort{display:none;align-self:center;padding:8px 18px;font-size:12px;border-color:var(--red);color:var(--red)}
#abort.show{display:block}
#sRev{gap:14px}
#sRev h1{color:var(--red)}
#revTimer{text-align:center;font-size:54px;font-weight:700;color:var(--red);letter-spacing:.08em}
#revChips{display:flex;justify-content:center;gap:8px}
#revPad{display:grid;grid-template-columns:1fr 1fr;gap:12px}
#revPad button{font-size:40px;padding:20px 0;border-color:var(--red)}
#revPad button:active{background:var(--red);color:var(--bg)}
#black{position:fixed;inset:0;display:none;flex-direction:column;align-items:center;justify-content:center;gap:14px;background:#000;z-index:48}
#black.show{display:flex}
#black h1{color:var(--dim);animation:rec 2.4s steps(1) infinite}
#toast{position:fixed;left:50%;top:56px;transform:translateX(-50%);background:var(--ink);color:var(--bg);padding:8px 14px;font-size:12px;letter-spacing:.2em;font-weight:700;opacity:0;transition:opacity .3s;z-index:46;pointer-events:none;white-space:nowrap}
#toast.on{opacity:1;transition:none}
#toast.bad{background:var(--red);color:var(--ink)}
#toast.ok{background:var(--bg);color:var(--ink);border:2px solid var(--ink)}
#toast.ok:before{content:"\2713  "}
#result h1.win{color:var(--ink);background:var(--bg);box-shadow:0 0 0 6px var(--bg),0 0 0 8px var(--ink)}
footer{text-align:center;font-size:10px;letter-spacing:.3em;color:var(--dim);padding-top:8px;border-top:1px solid var(--line)}
</style>
</head>
<body>
<div id="app">
 <header><span><b>MINISTRY RELAY</b> // UNIT 7</span><span id="link">NO CARRIER</span></header>
 <div id="lost">CARRIER LOST. RETRYING...</div>

 <section id="sPair" class="screen">
  <div class="stamp">RESTRICTED</div>
  <h1>IDENTIFY DEVICE</h1>
  <div class="sub">ENTER THE 4-DIGIT CODE<br>SHOWN ON THE TERMINAL HUD</div>
  <input id="code" inputmode="numeric" pattern="[0-9]*" maxlength="4" autocomplete="off">
  <button id="pairBtn">LINK</button>
  <div id="pairErr"></div>
 </section>

 <section id="sIdle" class="screen">
  <div id="linkState"><b>LINK ESTABLISHED</b></div>
  <div class="row" id="trRow"><span>TRACE</span><div class="bar"><div id="trFill"></div></div><span id="trVal">0</span></div>
  <div id="abil"></div>
  <div id="pick"><div id="pickTitle"></div><div id="pickList"></div><button id="pickCancel">CANCEL</button></div>
  <div id="noOps" class="sub">AWAITING TERMINAL BREACH...<br>KEEP THIS SCREEN OPEN.<br>THE MINISTRY IS LISTENING.</div>
  <div id="feed"></div>
 </section>

 <section id="sRev" class="screen">
  <div class="stamp">REVERSE TRACE</div>
  <h1>THEY ARE TRACING YOU</h1>
  <div id="revTimer">--</div>
  <div class="sub">ENTER THE COUNTER-SIGNATURE</div>
  <div id="revChips"></div>
  <div id="revPad"></div>
 </section>

 <section id="sHack" class="screen">
  <div class="bpm"><span>BPM</span><div class="bar"><div id="bpmFill"></div><div id="bpmMark"></div></div><span id="bpmVal">--</span></div>
  <div id="title"></div>
  <div id="seqView">
   <div id="chips"></div>
   <div id="pad"><button data-d="1">1</button><button data-d="2">2</button><button data-d="3">3</button><button data-d="4">4</button></div>
  </div>
  <div id="routeView">
   <svg id="board" xmlns="http://www.w3.org/2000/svg"></svg>
  </div>
  <div id="hint"></div>
  <button id="abort">ABORT BREACH</button>
 </section>
 <footer id="slogan">THE MINISTRY SEES ALL</footer>
</div>
<div id="flash"></div>
<div id="result"><h1 id="resTitle"></h1><div class="sub" id="resSub"></div></div>
<div id="black"><h1>NO SIGNAL</h1><div class="sub" id="blackSub"></div></div>
<div id="toast"></div>

<script>
(function(){
"use strict";
var $=function(id){return document.getElementById(id)};
var NS="http://www.w3.org/2000/svg";
var code=localStorage.getItem("cnCode")||"";
var last=null, pending=0, polling=false, boardKey="", turns=[], tileEls=[], srcEl=null, tgtEl=null;
var seen={alert:-1,glitch:-1,result:-1};
)CNHTML",
R"CNHTML(var evEpoch=0,evSince=0,feed=[],abilKey="",picking=null,pickTimer=0,revKey="",revIn="",toastT=0,evLive=false,winT=0;

function show(id){["sPair","sIdle","sHack","sRev"].forEach(function(s){$(s).classList.toggle("show",s===id)})}
function vib(ms){if(navigator.vibrate){try{navigator.vibrate(ms)}catch(e){}}}
function el(tag,attrs,parent){var e=document.createElementNS(NS,tag);for(var k in attrs){e.setAttribute(k,attrs[k])}if(parent){parent.appendChild(e)}return e}

function api(path,method){
 return fetch(path+(path.indexOf("?")<0?"?":"&")+"code="+encodeURIComponent(code),{method:method||"GET",cache:"no-store"})
  .then(function(r){
   if(r.status===403){var e=new Error("pair");e.pair=true;throw e}
   if(!r.ok){throw new Error("http "+r.status)}
   return r.json();
  });
}

function setLink(on){$("link").textContent=on?"LIVE":"NO CARRIER";$("link").classList.toggle("on",on);$("lost").classList.toggle("show",!on&&!!last)}

function poll(){
 if(!code){polling=false;show("sPair");return}
 polling=true;
 api("/state?since="+evSince).then(function(s){setLink(true);if(pending===0){apply(s)}})
 .catch(function(e){
   if(e.pair){code="";localStorage.removeItem("cnCode");polling=false;last=null;setLink(false);$("pairErr").textContent="WRONG CODE";show("sPair");return}
   setLink(false);
 })
 .then(function(){if(polling){setTimeout(poll,150)}});
}

function pair(){
 var v=$("code").value.replace(/\D/g,"");
 if(v.length!==4){$("pairErr").textContent="4 DIGITS";return}
 code=v;localStorage.setItem("cnCode",v);$("pairErr").textContent="";
 if(!polling){poll()}
}

function feedback(s){
 if(seen.alert>=0&&s.alert>seen.alert){var f=$("flash");f.classList.add("on");setTimeout(function(){f.classList.remove("on")},60);vib([120,60,120])}
 if(seen.glitch>=0&&s.glitch>seen.glitch){var b=$("board");b.classList.remove("shake");void b.getBoundingClientRect();b.classList.add("shake");vib(40)}
 if(seen.result>=0&&s.resultSerial>seen.result&&s.result!=="none"){
   var ok=s.result==="breached";
   banner(ok?"ACCESS GRANTED":"BREACH ABORTED",ok?"DOOR UNSEALED":"CONNECTION SEVERED",ok?"ok":"bad");vib(ok?[60,40,200]:200);
 }
 seen.alert=s.alert;seen.glitch=s.glitch;seen.result=s.resultSerial;
}

function apply(s){
 feedback(s);
 events(s);
 last=s;
 var w=s.whisper;
 $("black").classList.toggle("show",!!w&&w.link==="blackout");
 if(w&&w.link==="blackout"){$("blackSub").textContent="CARRIER LOST // RETRY IN "+Math.ceil(w.timer)+"S";closePick()}
 if(w&&w.link==="reverse"){closePick();show("sRev");drawRev(w);return}
 revKey="";
 if(!s.active){show("sIdle");drawOps(s);return}
 closePick();
 show("sHack");
 $("abort").classList.toggle("show",!!s.remote);
 var pct=Math.min(100,100*s.bpm/Math.max(1,s.maxBpm));
 $("bpmFill").style.width=pct+"%";
 $("bpmMark").style.left=Math.min(100,100*s.glitchBpm/Math.max(1,s.maxBpm))+"%";
 $("bpmVal").textContent=s.bpm;
 var route=s.mode==="route"&&s.puzzle;
 var hot=route&&s.bpm>s.glitchBpm;
 $("bpmVal").classList.toggle("hot",!!hot);$("bpmFill").classList.toggle("hot",!!hot);
 $("bpmMark").style.display=route?"block":"none";
 $("title").textContent=(s.remote?"REMOTE // ":"")+(s.title||"BREACH").toUpperCase();
 $("seqView").style.display=route?"none":"block";
 $("routeView").style.display=route?"block":"none";
 var hint=$("hint");
 if(route){
  drawBoard(s.puzzle);
  hint.textContent=hot?"PULSE DETECTED: STEADY YOUR HAND":"TAP TILES TO ROUTE THE SIGNAL. AVOID ICE.";
  hint.classList.toggle("warn",!!hot);
 }else{
  drawChips(s.sequence,s.step);
  hint.textContent="ENTER THE CIPHER SEQUENCE";hint.classList.remove("warn");
 }
}

var EVTXT={level:function(t){return "SECTOR "+t},hack_start:function(t){return "BREACH OPENED: "+t},
 hack_result:function(t){return t==="breached"?"BREACH COMPLETE":"BREACH ABORTED"},hack_error:function(){return "KAELEN: WRONG CIPHER"},
 ice_trace:function(t){return t==="whisper"?"ICE CONTACT // TRACE UP":"ICE CONTACT"},glitch:function(){return "SIGNAL GLITCH"},
 ability:function(t){return "EXEC "+t.toUpperCase()},ability_denied:function(t){return "DENIED "+t.toUpperCase()},
 link:function(t){return "LINK "+t.toUpperCase()},reverse_start:function(){return "REVERSE TRACE DETECTED"},
 counter_ok:function(){return "COUNTER-HACK ACCEPTED"},counter_fail:function(){return "COUNTER-HACK REJECTED"},
 counter_timeout:function(){return "TRACE COMPLETE"},blackout_start:function(){return "BLACKOUT"},
 blackout_end:function(){return "CARRIER RESTORED"},trace_down:function(t){return "KAELEN CUT THE TRACE -"+t}};
var EVWARN={ice_trace:1,ability_denied:1,reverse_start:1,counter_fail:1,counter_timeout:1,blackout_start:1,hack_error:1};
var REASON={cooldown:"RECHARGING",busy:"LINE BUSY",target:"TARGET LOST",hacked:"ALREADY OPEN",reverse:"TRACE IN PROGRESS",
 blackout:"NO SIGNAL",unavailable:"NOT AVAILABLE",nocamera:"NO CAMERA",noplayer:"NO AGENT",paused:"AGENT PAUSED",
 wrong:"WRONG SIGNATURE",nohack:"NOTHING TO ABORT",unknown:"UNKNOWN COMMAND",error:"RELAY ERROR"};

function toast(msg,bad,ok){var t=$("toast");t.textContent=msg;t.classList.toggle("bad",!!bad);t.classList.toggle("ok",!!ok);t.classList.add("on");clearTimeout(toastT);toastT=setTimeout(function(){t.classList.remove("on")},ok?2200:1600)}
function win(msg){toast(msg,false,true);vib([30,40,30])}
function banner(title,sub,cls){$("resTitle").textContent=title;$("resTitle").className=cls;$("resSub").textContent=sub;$("result").classList.add("show");clearTimeout(winT);winT=setTimeout(function(){$("result").classList.remove("show")},2200)}
var OKTXT={ping:"TARGET MARKED",distract:"NOISE PLANTED",door:"LINE OPEN // ROUTE THE SIGNAL",loop:"CAMERA LOOPED",abort:"ROUTE DROPPED"};

function events(s){
 if(s.epoch===undefined||!s.events){return}
 if(s.epoch!==evEpoch){evEpoch=s.epoch;evSince=0;evLive=false;feed=[];drawFeed();return}
 var live=evLive;evLive=true;
 if(s.dropped){feed.unshift({t:"... RECORDS LOST ...",w:true})}
 (s.events||[]).forEach(function(e){
  if(e.seq<=evSince){return}
  evSince=e.seq;
  var f=EVTXT[e.type],txt=f?f(e.text||""):(e.type.toUpperCase()+(e.text?" "+e.text:""));
  feed.unshift({t:txt,w:!!EVWARN[e.type]});
  if(!live){return}
  if(e.type==="reverse_start"){vib([200,80,200,80,200])}
  else if(e.type==="counter_ok"){banner("TRACE SHAKEN","LINK SECURE // YOU'RE A GHOST","win");vib([60,40,60,40,200])}
  else if(e.type==="blackout_end"){banner("CARRIER RESTORED","WHISPER BACK ON THE LINE","win");vib([60,40,200])}
  else if(e.type==="trace_down"){win("KAELEN CUT TRACE -"+(e.text||"0"))}
  else if(e.type==="blackout_start"){vib(600)}
  else if(e.type==="counter_fail"){var fl=$("flash");fl.classList.add("on");setTimeout(function(){fl.classList.remove("on")},60);vib(150)}
 });
 if(typeof s.seq==="number"&&s.seq>evSince&&!(s.events||[]).length){evSince=s.seq}
 feed=feed.slice(0,6);drawFeed();
}

function drawFeed(){var f=$("feed");f.innerHTML="";feed.forEach(function(x){var d=document.createElement("div");d.textContent="> "+x.t;if(x.w){d.className="warn"}f.appendChild(d)})}

function drawOps(s){
 var w=s.whisper;
 $("noOps").style.display=w?"none":"block";
 $("trRow").style.display=w?"flex":"none";
 $("abil").style.display=(w&&!picking)?"flex":"none";
 if(!w){$("linkState").innerHTML="<b>LINK ESTABLISHED</b>";return}
 $("linkState").innerHTML="<b>WHISPER</b> // CHANNEL OPEN";
 var hot=w.trace>=70;
 $("trFill").style.width=Math.min(100,w.trace)+"%";$("trFill").classList.toggle("hot",hot);
 $("trVal").textContent=w.trace;$("trVal").classList.toggle("hot",hot);
 var key=w.abilities.map(function(a){return a.name}).join("|");
 var box=$("abil");
 if(key!==abilKey){
  abilKey=key;box.innerHTML="";
  w.abilities.forEach(function(a){
   var b=document.createElement("button");b.className="ab";b.setAttribute("data-n",a.name);
   b.appendChild(document.createElement("span"));b.appendChild(document.createElement("small"));
   b.addEventListener("click",function(){var cur=null;(last&&last.whisper?last.whisper.abilities:[]).forEach(function(x){if(x.name===a.name){cur=x}});if(cur){useAbility(cur)}});
   box.appendChild(b);
  });
 }
 w.abilities.forEach(function(a,i){
  var b=box.children[i];if(!b){return}
  b.children[0].textContent=a.label;
  b.children[1].textContent=!a.on?"OFFLINE":(a.left>0?"RECHARGE "+a.left.toFixed(1)+"S":"TRACE +"+a.cost);
  b.disabled=!a.on||a.left>0;
 });
}

function useAbility(a){
 if(a.target==="none"){send(a.name,"");return}
 picking=a;$("abil").style.display="none";$("pick").classList.add("show");
 $("pickTitle").textContent=a.label+" // SELECT "+(a.target==="enemy"?"TARGET":(a.target==="terminal"?"TERMINAL":"LOCATION"));
 $("pickList").innerHTML='<div class="sub">SCANNING...</div>';
 loadPick();clearInterval(pickTimer);pickTimer=setInterval(loadPick,1000);
}

function closePick(){
 if(!picking){return}
 picking=null;clearInterval(pickTimer);$("pick").classList.remove("show");
 if(last&&last.whisper){$("abil").style.display="flex"}
}

function dist(m,o){if(!m.player){return ""}var dx=o.x-m.player.x,dy=o.y-m.player.y;return Math.round(Math.sqrt(dx*dx+dy*dy)/100)+"M"}

function loadPick(){
 var a=picking;if(!a){return}
 api("/map").then(function(m){
  if(picking!==a){return}
  var items=[];
  if(a.target==="enemy"){(m.enemies||[]).forEach(function(e){if(e.state!=="down"){items.push({id:e.id,t:e.type.toUpperCase()+" #"+e.id,s:e.state.toUpperCase()+" "+dist(m,e)+(e.pinged?" MARKED":""),hot:e.state==="alert"})}})}
  else if(a.target==="terminal"){(m.terminals||[]).forEach(function(t){if(!t.hacked){items.push({id:t.id,t:"TERMINAL #"+t.id+(t.door>0?" > DOOR #"+t.door:""),s:dist(m,t)})}})}
  else{
   (m.doors||[]).forEach(function(d){items.push({id:d.id,t:"DOOR #"+d.id,s:dist(m,d)})});
   (m.terminals||[]).forEach(function(t){items.push({id:t.id,t:"TERMINAL #"+t.id,s:dist(m,t)})});
   (m.hides||[]).forEach(function(h){items.push({id:h.id,t:"COVER #"+h.id,s:dist(m,h)})});
  }
  var list=$("pickList");list.innerHTML="";
  if(!items.length){list.innerHTML='<div class="sub">NO VALID TARGETS</div>';return}
  items.forEach(function(it){
   var b=document.createElement("button");b.className="pi"+(it.hot?" hot":"");
   var l=document.createElement("span");l.textContent=it.t;var r=document.createElement("small");r.textContent=it.s;
   b.appendChild(l);b.appendChild(r);
   b.addEventListener("click",function(){send(a.name,"&target="+it.id);closePick()});
   list.appendChild(b);
  });
 }).catch(function(){});
}

function send(name,extra){
 vib(20);
 return api("/ability?name="+encodeURIComponent(name)+extra,"POST").then(function(r){
  if(r.ok){if(name!=="counter"){win(OKTXT[name]||"EXECUTED")}}else{toast(REASON[r.reason]||String(r.reason||"DENIED").toUpperCase(),true)}
  return r;
 }).catch(function(){toast("NO CARRIER",true)});
}

function shuffle(a){for(var i=a.length-1;i>0;i--){var j=Math.floor(Math.random()*(i+1)),t=a[i];a[i]=a[j];a[j]=t}return a}

function drawRev(w){
 $("revTimer").textContent=Math.max(0,w.timer).toFixed(1);
 var code=w.code||"";
 if(code!==revKey){revKey=code;revIn="";buildRevPad()}
 var c=$("revChips");c.innerHTML="";
 for(var i=0;i<code.length;i++){var e=document.createElement("div");e.className="chip"+(i<revIn.length?" done":(i===revIn.length?" cur":""));e.textContent=code.charAt(i);c.appendChild(e)}
}

function buildRevPad(){
 var p=$("revPad");p.innerHTML="";
 shuffle(["1","2","3","4"]).forEach(function(d){
  var b=document.createElement("button");b.textContent=d;
  b.addEventListener("pointerdown",function(ev){ev.preventDefault();revPress(d)});
  p.appendChild(b);
 });
}

function revPress(d){
 if(!revKey||revIn.length>=revKey.length){return}
 revIn+=d;vib(12);buildRevPad();
 if(last&&last.whisper){drawRev(last.whisper)}
 if(revIn.length===revKey.length){
  var guess=revIn;
  send("counter","&arg="+guess).then(function(r){if(!r||!r.ok){revIn="";if(last&&last.whisper){drawRev(last.whisper)}}});
 }
}

function drawChips(seq,step){
 var c=$("chips");c.innerHTML="";
)CNHTML",
R"CNHTML( (seq||[]).forEach(function(d,i){var e=document.createElement("div");e.className="chip"+(i<step?" done":(i===step?" cur":""));e.textContent=i<step?d:(i===step?"?":"\u2022");c.appendChild(e)});
}

function wire(type,g){
 if(type==="S"){el("line",{x1:50,y1:-2,x2:50,y2:102},g)}
 else if(type==="C"){el("path",{d:"M50 -2 L50 50 L102 50"},g)}
 else if(type==="T"){el("line",{x1:50,y1:-2,x2:50,y2:102},g);el("line",{x1:50,y1:50,x2:102,y2:50},g)}
 el("circle",{cx:50,cy:50,r:11},g);
 el("rect",{x:-2,y:-2,width:104,height:104},g);
}

function buildBoard(p){
 var svg=$("board");svg.innerHTML="";tileEls=[];turns=[];
 var n=p.size,W=n*100;
 svg.setAttribute("viewBox","-34 -4 "+(W+68)+" "+(W+8));
 for(var i=0;i<n*n;i++){
  var x=i%n,y=Math.floor(i/n),t=p.tiles[i],type=t.charAt(0);
  var g=el("g",{"class":"tile"+(type==="X"?" ice":""),transform:"translate("+(x*100)+" "+(y*100)+")"},svg);
  el("rect",{"class":"bg",x:3,y:3,width:94,height:94,rx:8},g);
  if(type==="X"){el("rect",{"class":"bar",x:14,y:28,width:72,height:9},g);el("rect",{"class":"bar",x:14,y:64,width:50,height:9},g);var tx=el("text",{x:50,y:56,"text-anchor":"middle"},g);tx.textContent="ICE";tileEls.push({g:g,w:null,ice:true});turns.push(0);continue}
  var w=el("g",{"class":"wire"},g);wire(type,w);
  (function(cx,cy){g.addEventListener("pointerdown",function(ev){ev.preventDefault();tap(cx,cy)})})(x,y);
  tileEls.push({g:g,w:w,ice:false});turns.push(-1);
 }
 srcEl=el("path",{"class":"port src",d:""},svg);
 tgtEl=el("path",{"class":"port",d:""},svg);
}

function drawBoard(p){
 var key=p.size+"|"+p.source+"|"+p.target+"|"+p.tiles.map(function(t){return t.charAt(0)}).join("");
 if(key!==boardKey){boardKey=key;buildBoard(p)}
 var n=p.size;
 for(var i=0;i<n*n;i++){
  var te=tileEls[i];if(!te){continue}
  te.g.classList.toggle("pow",p.powered.charAt(i)==="1");
  if(te.ice){continue}
  var r=parseInt(p.tiles[i].charAt(1),10);
  if(turns[i]<0){turns[i]=r}else{turns[i]+=((r-(turns[i]%4))+4)%4}
  te.w.style.transform="rotate("+(turns[i]*90)+"deg)";
 }
 var sy=p.source*100+50,ty=p.target*100+50,W=n*100;
 srcEl.setAttribute("d","M-30 "+(sy-16)+" L-4 "+sy+" L-30 "+(sy+16)+" Z");
 tgtEl.setAttribute("d","M"+(W+4)+" "+(ty-16)+" L"+(W+30)+" "+ty+" L"+(W+4)+" "+(ty+16)+" Z");
 tgtEl.classList.toggle("lit",!!p.solved);
 $("board").classList.toggle("trace",!!p.ice);
}

function tap(x,y){
 if(!last||!last.puzzle){return}
 var p=last.puzzle,i=y*p.size+x,t=p.tiles[i];
 if(t.charAt(0)==="X"){return}
 p.tiles[i]=t.charAt(0)+((parseInt(t.charAt(1),10)+1)%4);
 drawBoard(p);vib(8);
 pending++;
 api("/rotate?x="+x+"&y="+y,"POST").then(function(s){pending--;if(pending===0){apply(s)}}).catch(function(){pending--});
}

function press(d){
 vib(15);pending++;
 api("/input?digit="+d,"POST").then(function(s){pending--;if(pending===0){apply(s)}}).catch(function(){pending--});
}

Array.prototype.forEach.call(document.querySelectorAll("#pad button"),function(b){b.addEventListener("pointerdown",function(ev){ev.preventDefault();press(b.getAttribute("data-d"))})});
$("pairBtn").addEventListener("click",pair);
$("pickCancel").addEventListener("click",closePick);
$("abort").addEventListener("click",function(){send("abort","")});
$("code").addEventListener("keyup",function(e){if(e.key==="Enter"){pair()}});
$("code").value=code;
var slogans=["THE MINISTRY SEES ALL","SILENCE IS LOYALTY","OBEDIENCE IS SAFETY","EVERY SIGNAL IS RECORDED"],si=0;
setInterval(function(){si=(si+1)%slogans.length;$("slogan").textContent=slogans[si]},6000);
if(code){show("sIdle");poll()}else{show("sPair")}
})();
</script>
</body>
</html>
)CNHTML"
	};
}

const FString& CNCompanionPage::GetHtml()
{
	static const FString Html = []()
	{
		FString Result;
		for (const ANSICHAR* Chunk : PageChunks)
		{
			Result += ANSI_TO_TCHAR(Chunk);
		}
		return Result;
	}();
	return Html;
}
