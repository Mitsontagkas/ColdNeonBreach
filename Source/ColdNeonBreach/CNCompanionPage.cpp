// Fill out your copyright notice in the Description page of Project Settings.

#include "CNCompanionPage.h"

// The phone page is embedded in the binary so packaging needs no extra non-asset files.
// Plain HTML/CSS/JS, ASCII only. Split into chunks because MSVC limits a single string literal to ~16 KB.
// Contract with UCNCompanionSubsystem (all with ?code=<pairing code>):
//   GET /state?since=<seq>, POST /input?digit=1-4, POST /rotate?x=&y=,
//   GET /map (live schematic map, tap targeting), POST /ability?name=&target=&arg= (Whisper Ops abilities, counter-hack, abort).
//   Events "say" (speaker|NAME|seconds|audiofile|subtitle) and "say_cut" drive the dialogue subtitle (step 4).
//   GET /audio?f=<file> (step 5): the "say" audiofile (Kaelen / PA only) played through a Web Audio radio chain.
//   GET /logs, POST /decrypt?id=&answer=, POST /codex?id= (step 5b): encrypted logs, Redaction puzzle, send to Kaelen.
//   /state "logRev" changes when the logs change; events log_new / log_decrypted / log_sent / log_fail.
//   GET /cam?id=<camera map id> (step 6): JPEG of that camera (~3 fps while the feed is open; Trace rises),
//   or 409 {"error":"looped|off|blackout|reverse"} = NO SIGNAL. Map cameras carry "name".
//   /map "enemies" of type "searchlight" are drones (S4): "near" = dark ground under them, state "off" = blind.
//   /map "grid" (only with drones): {dip} seconds until the grid drops, or {out} seconds until it is back (0 = no limit).
//   /map carries only what the phone needs to draw Kaelen's floor: "z" on every entry and "walls" [x, y, half x, half y, yaw] that cross his height.
//   /state whisper.scan {pct, limit, hold, code} (S8): a terminal scans Kaelen. The code goes to POST /ability?name=counter and holds the Trace.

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
#bpmFill,#scPulse,#scTrace{height:100%;width:0;background:var(--ash);transition:width .2s,background .2s}
#bpmFill.hot,#scPulse.hot,#scTrace.hot{background:var(--red)}
#bpmMark,#scMark{position:absolute;top:-2px;bottom:-2px;width:2px;background:var(--red)}
#bpmVal,#scBpm,#scTr{width:64px;text-align:right;color:var(--ink);font-weight:700}
#bpmVal.hot,#scBpm.hot,#scTr.hot{color:var(--red);animation:rec .5s steps(1) infinite}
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
#abil{display:grid;grid-template-columns:repeat(4,1fr);gap:6px}
.ab{display:flex;flex-direction:column;align-items:flex-start;gap:5px;justify-content:space-between;padding:8px 6px;font-size:11px;text-align:left;letter-spacing:.04em}
.ab small{font-size:10px;color:var(--ash);letter-spacing:0;white-space:nowrap;font-weight:400}
.ab:disabled{border-color:var(--dim);color:var(--dim)}
.ab:disabled small{color:var(--dim)}
.ab:active:not(:disabled),#mapCancel:active{background:var(--ink);color:var(--bg)}
.ab.armed{background:var(--ink);color:var(--bg)}
.ab.armed small{color:var(--bg)}
#mapBox{display:none;flex:1 1 0;min-height:150px;flex-direction:column;border:1px solid var(--line);background:#0e0e0c}
#mapBox.show{display:flex}
#mapBox.armed{border-color:var(--ink)}
#mapHead{display:flex;justify-content:space-between;align-items:center;gap:8px;font-size:10px;letter-spacing:.1em;color:var(--ash);padding:4px 8px;border-bottom:1px solid var(--line);min-height:27px}
#mapBox.armed #mapHead{color:var(--ink);font-weight:700}
#mapCancel,#mapRange{font-size:10px;padding:3px 8px;border-color:var(--dim);color:var(--ash)}
#mapCancel{display:none}
#mapRange{margin-left:auto}
#mapBox.armed #mapCancel{display:block}
#dip{display:none;align-items:center;gap:10px;padding:5px 8px;font-size:12px;letter-spacing:.15em;color:var(--ash);border-bottom:1px solid var(--line)}
#dip.show{display:flex}
#dipFill{height:100%;width:0;background:var(--ash)}
#dipSec{width:34px;text-align:right;font-size:20px;color:var(--ink)}
#dip.soon #dipTxt,#dip.soon #dipSec{color:var(--red)}
#dip.soon #dipFill{background:var(--red)}
#dip.out{background:var(--ink);color:var(--bg);font-weight:700}
#dip.out #dipSec{color:var(--bg)}
#dip.out .bar{display:none}
#dip.out #dipTxt{flex:1}
#map{flex:1 1 0;width:100%;min-height:0;display:block;touch-action:none}
#map line,#map path,#map rect,#map circle,#map polygon{vector-effect:non-scaling-stroke}
#map .walls rect{fill:#24231d;stroke:#3b3930;stroke-width:1}
#map .faint{opacity:.22}
#map .halo{fill:rgba(233,228,214,.16)}
#map .edge{fill:var(--ink)}
#map .edge.red{fill:var(--red)}
#map .hide{fill:none;stroke:var(--dim);stroke-width:1}
#map .hide.busy{fill:var(--dim)}
#map .door{stroke:var(--ink);stroke-width:3;stroke-linecap:square}
#map .door.open{stroke:var(--dim);stroke-dasharray:3 3}
#map .term{fill:var(--ink)}
#map .term.done{fill:none;stroke:var(--dim);stroke-width:1}
#map .cone{fill:rgba(233,228,214,.05);stroke:rgba(233,228,214,.22);stroke-width:1}
#map .cone.eye.sweep{fill:none;stroke-dasharray:3 4}
#map .cone.suspicious{fill:rgba(233,228,214,.13);stroke:var(--ink)}
#map .cone.search{stroke:var(--red);stroke-dasharray:4 3}
#map .cone.alert{fill:rgba(179,36,28,.24);stroke:var(--red)}
#map .cone.looped{fill:none;stroke:var(--dim);stroke-dasharray:2 4}
#map .foe{fill:var(--ash)}
#map .foe.alert{fill:var(--red)}
#map .foe.down{fill:var(--dim)}
#map .drone{fill:var(--bg);stroke:var(--ink);stroke-width:1.5}
#map .drone.alert{stroke:var(--red);fill:var(--red)}
#map .drone.off{stroke:var(--dim)}
#map .cam{fill:var(--bg);stroke:var(--ash);stroke-width:1.5}
#map .cam.alert{stroke:var(--red);fill:var(--red)}
#map .cam.looped,#map .cam.off{stroke:var(--dim)}
#map .ping{fill:none;stroke:var(--ink);stroke-width:1;stroke-dasharray:2 2}
#map .me{fill:var(--ink)}
#map .me.hid{fill:var(--bg);stroke:var(--ink);stroke-width:2}
#map .head{stroke:var(--ink);stroke-width:2}
#map .tgt{fill:none;stroke:var(--ink);stroke-width:1.5;animation:rec .8s steps(1) infinite}
#map .mark{stroke:var(--red);stroke-width:2}
#map text{fill:var(--ash);font-family:inherit;font-weight:700;letter-spacing:.1em}
#map text.red{fill:var(--red)}
#noOps{display:none}
#feed{margin-top:auto;font-size:11px;letter-spacing:.1em;color:var(--dim);line-height:1.75;border-top:1px solid var(--line);padding-top:8px;height:5em;overflow:hidden;flex:none}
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
#revPad.off{opacity:.25;pointer-events:none}
#revChips{min-height:44px}
#scBars{display:none;flex-direction:column;gap:8px}
#scBars.show{display:flex}
#black{position:fixed;inset:0;display:none;flex-direction:column;align-items:center;justify-content:center;gap:14px;background:#000;z-index:48}
#black.show{display:flex}
#black h1{color:var(--dim);animation:rec 2.4s steps(1) infinite}
#toast{position:fixed;left:50%;top:56px;transform:translateX(-50%);background:var(--ink);color:var(--bg);padding:8px 14px;font-size:12px;letter-spacing:.2em;font-weight:700;opacity:0;transition:opacity .3s;z-index:46;pointer-events:none;white-space:nowrap}
#toast.on{opacity:1;transition:none}
#toast.bad{background:var(--red);color:var(--ink)}
#toast.ok{background:var(--bg);color:var(--ink);border:2px solid var(--ink)}
#toast.ok:before{content:"\2713  "}
#result h1.win{color:var(--ink);background:var(--bg);box-shadow:0 0 0 6px var(--bg),0 0 0 8px var(--ink)}
#say{position:fixed;left:10px;right:10px;bottom:34px;z-index:44;background:var(--bg);box-shadow:0 -10px 18px var(--bg);border:1px solid var(--line);border-left:3px solid var(--ink);padding:9px 12px 10px;opacity:0;transform:translateY(8px);transition:opacity .25s,transform .25s;pointer-events:none}
#say.on{opacity:1;transform:none}
#say.k{border-left:4px double var(--ash)}
#sayWho{font-size:10px;letter-spacing:.3em;color:var(--dim);margin-bottom:5px}
#sayWho b{color:var(--ink);font-weight:700}
#sayTxt{font-size:14px;line-height:1.45;color:var(--ink);letter-spacing:.02em;min-height:1.45em}
#auRow{display:flex;align-items:center;gap:10px;font-size:11px;letter-spacing:.18em;color:var(--ash)}
#auBtn{flex:0 0 auto;font-size:11px;padding:7px 10px;letter-spacing:.18em;border-color:var(--dim);color:var(--ash)}
#auBtn.need{border-color:var(--red);color:var(--red);animation:rec 1.2s steps(1) infinite}
#auBtn.on{border-color:var(--ink);color:var(--ink)}
)CNHTML",
R"CNHTML(#auVol{flex:1;accent-color:#e9e4d6;height:18px;min-width:0}
#auVol.off{opacity:.25}
#lgBtn{display:none;width:100%;font-size:12px;padding:9px 10px;letter-spacing:.2em;text-align:left;border-color:var(--dim);color:var(--ash)}
#lgBtn.show{display:flex;justify-content:space-between;align-items:center}
#lgBtn.new{border-color:var(--ink);color:var(--ink)}
#lgBadge{font-size:11px;padding:1px 7px;background:var(--red);color:var(--ink);letter-spacing:.1em}
#lgBadge:empty{display:none}
#lgBtn.new #lgBadge{animation:rec 1.2s steps(1) infinite}
#logs{position:fixed;inset:0;z-index:39;display:none;flex-direction:column;gap:12px;background:var(--bg);padding:14px 16px 16px;max-width:560px;margin:0 auto;overflow-y:auto;-webkit-overflow-scrolling:touch}
#logs.show{display:flex}
#lgHead{display:flex;justify-content:space-between;align-items:center;font-size:11px;letter-spacing:.24em;color:var(--ash);border-bottom:1px solid var(--dim);padding-bottom:8px}
#lgHead b{color:var(--ink)}
#lgHead button{font-size:10px;padding:4px 10px;border-color:var(--dim);color:var(--ash)}
#lgList{display:flex;flex-direction:column;gap:8px}
.lg{display:flex;flex-direction:column;gap:4px;padding:10px;text-align:left;font-size:13px;letter-spacing:.12em;border-color:var(--dim)}
.lg small{font-size:10px;color:var(--ash);font-weight:400;letter-spacing:.14em}
.lg.locked{border-color:var(--ink)}
.lg.locked small b{color:var(--red)}
.lg:active{background:var(--ink);color:var(--bg)}
#lgEmpty{display:none}
#lgView{display:none;flex-direction:column;gap:12px}
#lgView.show{display:flex}
#lgMeta{font-size:10px;letter-spacing:.2em;color:var(--ash);line-height:1.7}
#lgMeta b{display:block;font-size:15px;letter-spacing:.14em;color:var(--ink)}
#lgMeta .st{color:var(--red);font-weight:700}
#lgBody{font-size:15px;line-height:1.85;letter-spacing:.02em;white-space:pre-wrap;padding:12px;background:var(--panel);border:1px solid var(--line);border-left:3px solid var(--ink)}
.rd{display:inline-block;height:1.15em;vertical-align:-.2em;background:var(--ink);opacity:.9;cursor:pointer}
.rd.cur{background:var(--ink);outline:2px solid var(--red);outline-offset:1px;animation:rec 1s steps(1) infinite}
.rd.fill{height:auto;vertical-align:baseline;background:transparent;opacity:1;color:var(--ink);font-weight:700;border-bottom:1px dashed var(--red);padding:0 2px}
#lgBody.bad{animation:shk .3s;border-left-color:var(--red)}
#lgFrags{display:flex;flex-wrap:wrap;gap:8px}
#lgFrags button{font-size:13px;padding:9px 11px;letter-spacing:.12em;text-transform:uppercase}
#lgFrags button:disabled{border-color:var(--line);color:var(--dim)}
#lgFrags button:active:not(:disabled){background:var(--ink);color:var(--bg)}
#lgAct{display:flex;gap:10px}
#lgAct button{flex:1;font-size:14px;padding:12px 0}
#lgSubmit{border-color:var(--red);color:var(--red)}
#lgSubmit:disabled,#lgClear:disabled{border-color:var(--dim);color:var(--dim)}
#lgSubmit:active:not(:disabled){background:var(--red);color:var(--ink)}
#lgSend{font-size:14px;padding:13px 0}
#lgSend:active{background:var(--ink);color:var(--bg)}
#lgNote{text-align:left;font-size:11px}
#cam{position:fixed;inset:0;z-index:39;display:none;flex-direction:column;gap:12px;background:var(--bg);padding:14px 16px 16px;max-width:560px;margin:0 auto}
#cam.show{display:flex}
#camHead{display:flex;justify-content:space-between;align-items:center;font-size:11px;letter-spacing:.24em;color:var(--ash);border-bottom:1px solid var(--dim);padding-bottom:8px}
#camHead b{color:var(--ink)}
#camHead button{font-size:10px;padding:4px 10px;border-color:var(--dim);color:var(--ash)}
#camBox{position:relative;width:100%;aspect-ratio:16/9;background:#050505;border:1px solid var(--line);overflow:hidden}
#camImg{position:absolute;inset:0;width:100%;height:100%;object-fit:cover;filter:grayscale(1) contrast(1.3) brightness(1.05);image-rendering:pixelated}
#camScan{position:absolute;inset:0;pointer-events:none;background:radial-gradient(ellipse at 50% 50%,transparent 55%,rgba(0,0,0,.7) 100%),repeating-linear-gradient(0deg,rgba(0,0,0,.35) 0 1px,transparent 1px 3px);animation:camroll 7s linear infinite}
@keyframes camroll{0%{background-position:0 0,0 0}100%{background-position:0 0,0 60px}}
#camTs{position:absolute;left:8px;bottom:6px;font-size:10px;letter-spacing:.16em;color:var(--ink);text-shadow:0 0 3px #000}
#camRec{position:absolute;right:8px;top:6px;font-size:10px;letter-spacing:.2em;color:var(--red);font-weight:700;animation:rec 1.2s steps(1) infinite}
#camNo{position:absolute;inset:0;display:none;flex-direction:column;align-items:center;justify-content:center;gap:8px;background:repeating-linear-gradient(0deg,#0d0d0c 0 2px,#151513 2px 4px);text-align:center}
#camNo.show{display:flex}
#camNo b{font-size:20px;letter-spacing:.22em;color:var(--ash);animation:rec 2.4s steps(1) infinite}
#camNo span{font-size:10px;letter-spacing:.18em;color:var(--ash)}
#camLoop{font-size:13px;padding:12px 0}
#camLoop:disabled{border-color:var(--dim);color:var(--dim)}
#camLoop:active:not(:disabled){background:var(--ink);color:var(--bg)}
#camNote{font-size:10px}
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
  <div id="auRow"><button id="auBtn">TAP TO ENABLE AUDIO</button><input id="auVol" type="range" min="0" max="100" step="5" aria-label="Radio volume"></div>
  <button id="lgBtn"><span>ENCRYPTED SHARDS</span><span id="lgBadge"></span></button>
  <div class="row" id="trRow"><span>TRACE</span><div class="bar"><div id="trFill"></div></div><span id="trVal">0</span></div>
  <div id="abil"></div>
  <div id="mapBox"><div id="mapHead"><span id="mapHint">SCHEMATIC // LIVE</span><button id="mapRange">ZONE</button><button id="mapCancel">CANCEL</button></div><div id="dip"><span id="dipTxt"></span><div class="bar"><div id="dipFill"></div></div><b id="dipSec"></b></div><svg id="map" xmlns="http://www.w3.org/2000/svg" preserveAspectRatio="xMidYMid meet"></svg></div>
  <div id="noOps" class="sub">AWAITING TERMINAL BREACH...<br>KEEP THIS SCREEN OPEN.<br>THE MINISTRY IS LISTENING.</div>
  <div id="feed"></div>
 </section>

 <section id="sRev" class="screen">
  <div class="stamp" id="revStamp">REVERSE TRACE</div>
  <h1 id="revHead">THEY ARE TRACING YOU</h1>
  <div id="revTimer">--</div>
  <div id="scBars">
   <div class="row"><span>PULSE</span><div class="bar"><div id="scPulse"></div><div id="scMark"></div></div><span id="scBpm">--</span></div>
   <div class="row"><span>TRACE</span><div class="bar"><div id="scTrace"></div></div><span id="scTr">0</span></div>
  </div>
  <div class="sub" id="revSub">ENTER THE COUNTER-SIGNATURE</div>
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
<div id="logs">
 <div id="lgHead"><span><b>SHARDS</b> // <span id="lgWhere">INTERCEPTED</span></span><button id="lgClose">BACK</button></div>
 <div id="lgList"></div>
 <div id="lgEmpty" class="sub">NO SHARDS INTERCEPTED.<br>KAELEN MUST FIND THEM.</div>
 <div id="lgView">
  <div id="lgMeta"></div>
  <div id="lgBody"></div>
  <div id="lgFrags"></div>
  <div id="lgAct"><button id="lgClear">CLEAR</button><button id="lgSubmit">SUBMIT</button></div>
  <button id="lgSend">SEND TO KAELEN</button>
  <div id="lgNote" class="sub"></div>
 </div>
</div>
<div id="cam">
 <div id="camHead"><span><b id="camName">CAM</b> // <span id="camState">LIVE</span> // TRACE <b id="camTr">0</b></span><button id="camClose">CLOSE</button></div>
 <div id="camBox"><img id="camImg" alt=""><div id="camScan"></div><div id="camTs"></div><div id="camRec">REC</div><div id="camNo"><b>NO SIGNAL</b><span id="camWhy"></span></div></div>
 <button id="camLoop">LOOP THIS CAMERA</button>
 <div id="camNote" class="sub">THE MINISTRY NOTICES WHO WATCHES. TRACE RISES WHILE THIS FEED IS OPEN.</div>
</div>
<div id="flash"></div>
<div id="result"><h1 id="resTitle"></h1><div class="sub" id="resSub"></div></div>
<div id="black"><h1>NO SIGNAL</h1><div class="sub" id="blackSub"></div></div>
<div id="toast"></div>
<div id="say"><div id="sayWho"></div><div id="sayTxt"></div></div>

<script>
(function(){
"use strict";
var $=function(id){return document.getElementById(id)};
var NS="http://www.w3.org/2000/svg";
var code=localStorage.getItem("cnCode")||"";
var last=null, pending=0, polling=false, boardKey="", turns=[], tileEls=[], srcEl=null, tgtEl=null;
var seen={alert:-1,glitch:-1,result:-1};
var evEpoch=0,evSince=0,feed=[],abilKey="",armed=null,armT=0,map=null,mapBusy=false,mapU=1,tapMark=null,revKey="",revIn="",toastT=0,evLive=false,winT=0,sayT=0,sayTy=0;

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
 lgSync(s);
 var w=s.whisper;
 $("black").classList.toggle("show",!!w&&w.link==="blackout");
 if(w&&w.link==="blackout"){$("blackSub").textContent="CARRIER LOST // RETRY IN "+Math.ceil(w.timer)+"S";closePick();camShut()}
 if(w&&w.link==="reverse"){closePick();lgShut();camShut();show("sRev");drawRev(w);return}
 if(w&&w.scan&&!s.active){closePick();lgShut();camShut();show("sRev");drawScan(s);return}
 revKey="";
 if(!s.active){show("sIdle");drawOps(s);if(CAM.id>=0){camUi()}return}
 closePick();lgShut();camShut();
 show("sHack");
 $("abort").classList.toggle("show",!!s.remote);
 var pct=Math.min(100,100*s.bpm/Math.max(1,s.maxBpm));
)CNHTML",
R"CNHTML( $("bpmFill").style.width=pct+"%";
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
  var relay=s.mode==="relay";
  $("pad").style.display=relay?"none":"";
  drawChips(s.sequence,s.step);
  hint.textContent=relay?"KAELEN HAS THE CODE. HE IS TYPING IT.":"ENTER THE CIPHER SEQUENCE";hint.classList.remove("warn");
 }
}

var EVTXT={level:function(t){return "SECTOR "+t},hack_start:function(t){return "BREACH OPENED: "+t},
 hack_result:function(t){return t==="breached"?"BREACH COMPLETE":"BREACH ABORTED"},hack_error:function(){return "KAELEN: WRONG CIPHER"},hack_code:function(){return "CODE SENT TO KAELEN"},
 ice_trace:function(t){return t==="whisper"?"ICE CONTACT // TRACE UP":"ICE CONTACT"},glitch:function(){return "SIGNAL GLITCH"},
 ability:function(t){return "EXEC "+t.toUpperCase()},ability_denied:function(t){return "DENIED "+t.toUpperCase()},
 link:function(t){return "LINK "+t.toUpperCase()},reverse_start:function(){return "REVERSE TRACE DETECTED"},
 counter_ok:function(){return "COUNTER-HACK ACCEPTED"},counter_fail:function(){return "COUNTER-HACK REJECTED"},
 counter_timeout:function(){return "TRACE COMPLETE"},blackout_start:function(){return "BLACKOUT"},
 blackout_end:function(){return "CARRIER RESTORED"},trace_down:function(t){return "KAELEN CUT THE TRACE -"+t},
 scan_start:function(){return "IDENTIFY // KAELEN IS BEING SCANNED"},scan_hold:function(t){return "TRACE HELD "+t+"S"},
 scan_end:function(t){return t==="passed"?"NO ANOMALIES DETECTED":(t==="failed"?"KAELEN EXPOSED":"SCAN CUT SHORT")},
 cam_alert:function(){return "CAMERA ALARM // KAELEN SEEN"},cam_looped:function(){return "CAMERA ON LOOP"},cam_restored:function(){return "CAMERA FEED LIVE AGAIN"},
 log_new:function(t){return "SHARD INTERCEPTED: "+t.toUpperCase()},log_decrypted:function(t){return "DECRYPTED: "+t.toUpperCase()},
 log_sent:function(t){return "SENT TO KAELEN: "+t.toUpperCase()},log_fail:function(){return "REDACTION FAILED // TRACE UP"}};
var EVWARN={scan_start:1,cam_alert:1,ice_trace:1,ability_denied:1,reverse_start:1,counter_fail:1,counter_timeout:1,blackout_start:1,hack_error:1,log_fail:1};
var REASON={held:"TRACE ALREADY HELD",cooldown:"RECHARGING",busy:"LINE BUSY",target:"TARGET LOST",hacked:"ALREADY OPEN",reverse:"TRACE IN PROGRESS",
 blackout:"NO SIGNAL",unavailable:"NOT AVAILABLE",nocamera:"NO CAMERA",noplayer:"NO AGENT",paused:"AGENT PAUSED",
 wrong:"WRONG SIGNATURE",state:"ALREADY DECRYPTED",denied:"MINISTRY LOCK // CANNOT SEND",id:"SHARD LOST",answer:"BAD ANSWER",looped:"ALREADY LOOPED",nohack:"NOTHING TO ABORT",unknown:"UNKNOWN COMMAND",error:"RELAY ERROR"};

function toast(msg,bad,ok){var t=$("toast");t.textContent=msg;t.classList.toggle("bad",!!bad);t.classList.toggle("ok",!!ok);t.classList.add("on");clearTimeout(toastT);toastT=setTimeout(function(){t.classList.remove("on")},ok?2200:1600)}
function win(msg){toast(msg,false,true);vib([30,40,30])}
function banner(title,sub,cls){$("resTitle").textContent=title;$("resTitle").className=cls;$("resSub").textContent=sub;$("result").classList.add("show");clearTimeout(winT);winT=setTimeout(function(){$("result").classList.remove("show")},2200)}
var OKTXT={ping:"TARGET MARKED",distract:"NOISE PLANTED",door:"LINE OPEN // ROUTE THE SIGNAL",loop:"CAMERA LOOPED",abort:"ROUTE DROPPED"};

/* Dialogue subtitle (step 4). "say" text = speaker|NAME|seconds|audiofile|subtitle. TX = Whisper (you), RX = the others. */
function say(t){
 var p=t.split("|");if(p.length<5){return}
 var who=p[0],dur=parseFloat(p[2])||3,txt=p.slice(4).join("|"),w=$("sayWho"),el=$("sayTxt"),nb=document.createElement("b"),i=0;
 $("say").className=(who==="whisper"?"w":"k")+" on";
 w.textContent=who==="whisper"?"TX // ":"RX // ";nb.textContent=p[1];w.appendChild(nb);
 clearInterval(sayTy);el.textContent="";
 var step=Math.max(12,Math.min(40,dur*600/Math.max(1,txt.length)));
 sayTy=setInterval(function(){i+=1;el.textContent=txt.slice(0,i);if(i>=txt.length){clearInterval(sayTy)}},step);
 clearTimeout(sayT);sayT=setTimeout(sayOff,dur*1000+300);
 auPlay(p[3]);
}
function sayOff(){clearInterval(sayTy);clearTimeout(sayT);$("say").classList.remove("on")}

/* Phone audio (step 5). Kaelen and PA lines carry a file (GET /audio); Whisper lines never do.
   The voice goes through a radio chain like MS_RadioVoice on the PC: band-pass 300-3400 Hz, soft clip,
   static that follows Trace (full static in blackout) and a squelch burst on key-up / key-down.
   Browsers only start audio after a tap, hence TAP TO ENABLE AUDIO. */
var AU={ctx:null,on:localStorage.getItem("cnAudio")!=="0",vol:parseFloat(localStorage.getItem("cnVol")||"0.85"),buf:{},miss:{},src:null,live:false,tok:0,trace:0,master:null,noiseG:null,burstG:null};
var AU_BASE=0.02,AU_TRACE=0.08,AU_BLACK=0.35,AU_SQUELCH=0.15;
function auNoise(c,sec){var n=Math.floor(c.sampleRate*sec),b=c.createBuffer(1,n,c.sampleRate),d=b.getChannelData(0);for(var i=0;i<n;i++){d[i]=Math.random()*2-1}return b}
function auBuild(){
 var C=window.AudioContext||window.webkitAudioContext;if(!C){return false}
 var c=new C();AU.ctx=c;
 AU.master=c.createGain();AU.master.gain.value=AU.on?AU.vol:0;AU.master.connect(c.destination);
 var hp=c.createBiquadFilter();hp.type="highpass";hp.frequency.value=1500;hp.connect(AU.master);
 AU.noiseG=c.createGain();AU.noiseG.gain.value=0;AU.noiseG.connect(hp);
 AU.burstG=c.createGain();AU.burstG.gain.value=0;AU.burstG.connect(hp);
 var ns=c.createBufferSource();ns.buffer=auNoise(c,2);ns.loop=true;ns.connect(AU.noiseG);ns.connect(AU.burstG);ns.start();
 return true;
}
function auUnlock(){
 if(!AU.on){auUi();return}
 if(!AU.ctx&&!auBuild()){auUi();return}
 if(AU.ctx.state!=="running"){var r=AU.ctx.resume();if(r&&r.then){r.then(auUi,auUi)}}
 auUi();
}
function auReady(){return !!(AU.ctx&&AU.on&&AU.ctx.state==="running")}
function auUi(){
 var b=$("auBtn"),need=AU.on&&!(AU.ctx&&AU.ctx.state==="running");
 b.textContent=!AU.on?"AUDIO OFF":(need?"TAP TO ENABLE AUDIO":"AUDIO ON");
 b.className=!AU.on?"":(need?"need":"on");
 $("auVol").classList.toggle("off",!AU.on);
 if(AU.master){AU.master.gain.value=AU.on?AU.vol:0}
}
function auLevel(){return $("black").classList.contains("show")?AU_BLACK:AU_BASE+AU_TRACE*Math.max(0,Math.min(1,AU.trace))}
function auSquelch(){if(!AU.ctx){return}var t=AU.ctx.currentTime,g=AU.burstG.gain;g.cancelScheduledValues(t);g.setValueAtTime(AU_SQUELCH,t);g.linearRampToValueAtTime(0,t+0.12)}
function auStatic(on){if(!AU.ctx){return}var t=AU.ctx.currentTime,g=AU.noiseG.gain;g.cancelScheduledValues(t);g.setValueAtTime(g.value,t);g.linearRampToValueAtTime(on?auLevel():0,t+0.05)}
function auSetTrace(v){AU.trace=v;if(AU.live){auStatic(true)}}
function auStop(cut){
 AU.tok++;
 if(AU.src){try{AU.src.onended=null;AU.src.stop()}catch(e){}AU.src=null}
 if(AU.live){AU.live=false;auStatic(false);if(cut){auSquelch()}}
}
function auDecode(ab){return new Promise(function(res,rej){var p=AU.ctx.decodeAudioData(ab,res,rej);if(p&&p.then){p.then(res,rej)}})}
function auLoad(f){
 if(AU.buf[f]){return Promise.resolve(AU.buf[f])}
 return fetch("/audio?f="+encodeURIComponent(f)+"&code="+encodeURIComponent(code))
  .then(function(r){if(!r.ok){var e=new Error("http "+r.status);e.status=r.status;throw e}return r.arrayBuffer()})
  .then(auDecode).then(function(b){AU.buf[f]=b;return b});
}
function auPlay(f){
 auStop(false);
 if(!f||AU.miss[f]||!auReady()){return}
 var tok=AU.tok;
 auLoad(f).then(function(b){
  if(tok!==AU.tok||!auReady()){return}
  var c=AU.ctx,s=c.createBufferSource();s.buffer=b;
  var hp=c.createBiquadFilter();hp.type="highpass";hp.frequency.value=300;
  var lp=c.createBiquadFilter();lp.type="lowpass";lp.frequency.value=3400;
  var ws=c.createWaveShaper(),k=3,n=1024,cv=new Float32Array(n);for(var i=0;i<n;i++){var x=i*2/(n-1)-1;cv[i]=(1+k)*x/(1+k*Math.abs(x))}ws.curve=cv;
  var vg=c.createGain();vg.gain.value=0.7;
  s.connect(hp);hp.connect(lp);lp.connect(ws);ws.connect(vg);vg.connect(AU.master);
  s.onended=function(){if(AU.src===s){AU.src=null;AU.live=false;auStatic(false);auSquelch()}};
  AU.src=s;AU.live=true;auSquelch();auStatic(true);s.start();
 }).catch(function(e){if(e&&e.status){AU.miss[f]=1}if(window.console){console.warn("audio",f,e&&e.message)}});
}

function events(s){
 if(s.epoch===undefined||!s.events){return}
 if(s.epoch!==evEpoch){evEpoch=s.epoch;evSince=0;evLive=false;feed=[];drawFeed();return}
 var live=evLive;evLive=true;
 if(s.dropped){feed.unshift({t:"... RECORDS LOST ...",w:true})}
 (s.events||[]).forEach(function(e){
  if(e.seq<=evSince){return}
  evSince=e.seq;
  if(e.type==="say"||e.type==="say_cut"){if(live){if(e.type==="say"){say(e.text||"")}else{sayOff();auStop(true)}}return}
  var f=EVTXT[e.type],txt=f?f(e.text||""):(e.type.toUpperCase()+(e.text?" "+e.text:""));
  feed.unshift({t:txt,w:!!EVWARN[e.type]});
  if(!live){return}
  if(e.type==="reverse_start"){vib([200,80,200,80,200])}
  else if(e.type==="scan_start"){vib([120,60,120,60,120])}
  else if(e.type==="scan_hold"){vib([30,40,30])}
  else if(e.type==="hack_code"){win("CODE SENT TO KAELEN")}
  else if(e.type==="scan_end"){if(e.text==="passed"){banner("NO ANOMALIES","KAELEN WALKS OUT","win");vib([60,40,200])}else if(e.text==="failed"){banner("KAELEN EXPOSED","ENFORCERS INBOUND","bad");vib(400)}}
  else if(e.type==="counter_ok"){banner("TRACE SHAKEN","LINK SECURE // YOU'RE A GHOST","win");vib([60,40,60,40,200])}
  else if(e.type==="blackout_end"){banner("CARRIER RESTORED","WHISPER BACK ON THE LINE","win");vib([60,40,200])}
  else if(e.type==="cam_alert"){var fa=$("flash");fa.classList.add("on");setTimeout(function(){fa.classList.remove("on")},60);vib([100,50,100])}
  else if(e.type==="trace_down"){win("KAELEN CUT TRACE -"+(e.text||"0"))}
  else if(e.type==="blackout_start"){vib(600)}
  else if(e.type==="log_new"){toast("ENCRYPTED SHARD INTERCEPTED");vib([40,40,40,40,40])}
  else if(e.type==="counter_fail"){var fl=$("flash");fl.classList.add("on");setTimeout(function(){fl.classList.remove("on")},60);vib(150)}
 });
 if(typeof s.seq==="number"&&s.seq>evSince&&!(s.events||[]).length){evSince=s.seq}
 feed=feed.slice(0,4);drawFeed();
}

function drawFeed(){var f=$("feed");f.innerHTML="";feed.forEach(function(x){var d=document.createElement("div");d.textContent="> "+x.t;if(x.w){d.className="warn"}f.appendChild(d)})}

function drawOps(s){
 var w=s.whisper;
 $("noOps").style.display=w?"none":"block";
 $("trRow").style.display=w?"flex":"none";
 $("abil").style.display=w?"grid":"none";
 $("mapBox").classList.toggle("show",!!w);
 if(!w){$("linkState").innerHTML="<b>LINK ESTABLISHED</b>";return}
 $("linkState").innerHTML="<b>WHISPER</b> // CHANNEL OPEN";
 var hot=w.trace>=70;
 $("trFill").style.width=Math.min(100,w.trace)+"%";$("trFill").classList.toggle("hot",hot);
 auSetTrace(w.trace/100);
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
  armUi();
 }
 w.abilities.forEach(function(a,i){
  var b=box.children[i];if(!b){return}
  b.children[0].textContent=a.label;
  b.children[1].textContent=!a.on?"OFFLINE":(a.left>0?"WAIT "+Math.ceil(a.left)+"S":"TRACE +"+a.cost);
  b.disabled=!a.on||a.left>0;
 });
}

/* Encrypted logs (step 5b). GET /logs whenever /state "logRev" changes. A locked log carries only the text
   around the bars (parts), the bar lengths and the shuffled fragments; the PC checks the answer (fragment indices). */
var LG={rev:-1,busy:false,list:[],open:-1,fill:{}};
function lgSync(s){
 if(typeof s.logRev!=="number"||s.logRev===LG.rev||LG.busy){return}
 LG.busy=true;var want=s.logRev;
 api("/logs").then(function(r){LG.rev=want;LG.list=r.logs||[];lgDraw()}).catch(function(){}).then(function(){LG.busy=false});
}
)CNHTML",
R"CNHTML(function lgFind(id){var o=null;LG.list.forEach(function(l){if(l.id===id){o=l}});return o}
function lgFill(l){var f=LG.fill[l.id];if(!f||f.length!==l.bars.length){f=l.bars.map(function(){return -1});LG.fill[l.id]=f}return f}
function lgDraw(){
 var locked=0;LG.list.forEach(function(l){if(l.state==="locked"){locked++}});
 var b=$("lgBtn");b.classList.toggle("show",LG.list.length>0);b.classList.toggle("new",locked>0);
 $("lgBadge").textContent=locked>0?locked+" LOCKED":"";
 if(!$("logs").classList.contains("show")){return}
 var l=LG.open>=0?lgFind(LG.open):null;
 if(l){lgView(l)}else{LG.open=-1;lgList()}
}
function lgShow(id){camShut();LG.open=id;$("logs").classList.add("show");$("logs").scrollTop=0;lgDraw()}
function lgShut(){$("logs").classList.remove("show");LG.open=-1}
function lgList(){
 $("lgView").classList.remove("show");$("lgList").style.display="flex";
 $("lgWhere").textContent="INTERCEPTED";$("lgClose").textContent="CLOSE";
 $("lgEmpty").style.display=LG.list.length?"none":"block";
 var box=$("lgList");box.innerHTML="";
 LG.list.slice().reverse().forEach(function(l){
  var b=document.createElement("button"),t=document.createElement("span"),m=document.createElement("small"),st=document.createElement("b");
  b.className="lg "+l.state;t.textContent=String(l.title).toUpperCase();b.appendChild(t);
  st.textContent=l.state==="locked"?"ENCRYPTED":(l.state==="codex"?"SENT TO KAELEN":"DECRYPTED");m.appendChild(st);
  m.appendChild(document.createTextNode(" // "+String(l.author||"UNKNOWN").toUpperCase()+(l.state==="locked"?" // TRACE +"+l.cost:"")+(l.kind==="progression"?" // PRIORITY":"")));
  b.appendChild(m);b.addEventListener("click",function(){vib(10);lgShow(l.id)});box.appendChild(b);
 });
}
function lgView(l){
 var locked=l.state==="locked",meta=$("lgMeta"),body=$("lgBody"),fb=$("lgFrags"),note="";
 $("lgList").style.display="none";$("lgEmpty").style.display="none";$("lgView").classList.add("show");
 $("lgWhere").textContent=locked?"REDACTED":"CLEAR TEXT";$("lgClose").textContent="BACK";
 meta.innerHTML="";var bt=document.createElement("b"),st=document.createElement("span");
 bt.textContent=String(l.title).toUpperCase();meta.appendChild(bt);
 st.className="st";st.textContent=locked?"ENCRYPTED // LEVEL "+l.level:(l.state==="codex"?"IN KAELEN'S CODEX":"DECRYPTED");
 meta.appendChild(st);meta.appendChild(document.createTextNode(" // "+String(l.author||"UNKNOWN").toUpperCase()));
 body.innerHTML="";fb.innerHTML="";
 fb.style.display=locked?"flex":"none";$("lgAct").style.display=locked?"flex":"none";
 $("lgSend").style.display=l.state==="decrypted"&&l.canSend?"block":"none";
 if(locked){
  var f=lgFill(l),cur=f.indexOf(-1);
  (l.parts||[]).forEach(function(p,i){
   body.appendChild(document.createTextNode(p));
   if(i>=l.bars.length){return}
   var r=document.createElement("span");
   r.className="rd"+(f[i]>=0?" fill":(i===cur?" cur":""));
   if(f[i]>=0){r.textContent=l.frags[f[i]]}else{r.style.width=(Math.max(3,l.bars[i])+1)+"ch"}
   r.addEventListener("click",function(){if(f[i]>=0){f[i]=-1;vib(10);lgView(l)}});
   body.appendChild(r);
  });
  (l.frags||[]).forEach(function(w,j){
   var b=document.createElement("button");b.textContent=w;b.disabled=f.indexOf(j)>=0;
   b.addEventListener("click",function(){var k=f.indexOf(-1);if(k<0||f.indexOf(j)>=0){return}f[k]=j;vib(12);lgView(l)});
   fb.appendChild(b);
  });
  $("lgSubmit").disabled=cur>=0;$("lgClear").disabled=f.every(function(x){return x<0});
  note="TAP THE WORDS IN READING ORDER. TAP A FILLED BAR TO TAKE IT BACK. DECRYPTING COSTS TRACE +"+l.cost+"; A WRONG ANSWER ALSO RAISES TRACE."+(l.mistakes?" FAILED ATTEMPTS: "+l.mistakes+".":"");
 }else{
  body.textContent=l.body||"";
  if(l.ai){note="DECRYPTED BY THE RELAY AI WHILE YOU WERE OFF THE LINE."}
  else if(l.state==="decrypted"&&!l.canSend){note="MINISTRY LOCK: THIS ONE STAYS ON YOUR SCREEN."}
  else if(l.state==="decrypted"){note="KAELEN CANNOT READ IT UNTIL YOU SEND IT."}
 }
 $("lgNote").textContent=note;
}
function lgSubmit(){
 var l=lgFind(LG.open);if(!l||l.state!=="locked"){return}
 var f=lgFill(l);if(f.indexOf(-1)>=0){return}
 $("lgSubmit").disabled=true;vib(20);
 api("/decrypt?id="+l.id+"&answer="+f.join(","),"POST").then(function(r){
  if(r.ok){delete LG.fill[l.id];LG.rev=-1;win("SHARD DECRYPTED");vib([60,40,200]);return}
  if(r.reason==="wrong"){
   delete LG.fill[l.id];LG.rev=-1;
   var fl=$("flash"),b=$("lgBody");fl.classList.add("on");setTimeout(function(){fl.classList.remove("on")},60);vib([150,60,150]);
   toast("REDACTION FAILED // TRACE UP",true);lgView(l);b.classList.remove("bad");void b.offsetWidth;b.classList.add("bad");return;
  }
  toast(REASON[r.reason]||String(r.reason||"DENIED").toUpperCase(),true);lgView(l);
 }).catch(function(){toast("NO CARRIER",true);lgView(l)});
}
function lgSend(){
 var l=lgFind(LG.open);if(!l){return}
 $("lgSend").disabled=true;vib(20);
 api("/codex?id="+l.id,"POST").then(function(r){
  if(r.ok){LG.rev=-1;win("SENT TO KAELEN")}else{toast(REASON[r.reason]||String(r.reason||"DENIED").toUpperCase(),true)}
 }).catch(function(){toast("NO CARRIER",true)}).then(function(){$("lgSend").disabled=false});
}

/* Camera feed (step 6). Tap a camera on the map (no ability armed). GET /cam?id= returns a JPEG (the PC
   sends at most ~3 new frames a second) or a 409 with the reason there is no picture. Trace rises while open. */
var CAM={id:-1,name:"",busy:false,url:"",tk:0};
var CAMWHY={looped:"FEED ON LOOP // IT IS WATCHING YESTERDAY",off:"CAMERA OFFLINE",blackout:"CARRIER LOST",reverse:"TRACE IN PROGRESS",camera:"CAMERA LOST",capture:"RELAY ERROR",error:"RELAY ERROR"};
function camOpen(c){
 lgShut();disarm();CAM.id=c.id;CAM.name=c.name||("CAM-"+c.id);clearTimeout(CAM.tk);
 $("camName").textContent=CAM.name;$("camImg").removeAttribute("src");camNo("");camUi();
 $("cam").classList.add("show");vib(15);camPull();
}
function camShut(){
 if(CAM.id<0){return}
 CAM.id=-1;clearTimeout(CAM.tk);$("cam").classList.remove("show");
 if(CAM.url){URL.revokeObjectURL(CAM.url);CAM.url=""}
}
function camNo(why){$("camNo").classList.toggle("show",!!why);$("camWhy").textContent=why?(CAMWHY[why]||String(why).toUpperCase()):"";$("camState").textContent=why?"NO SIGNAL":"LIVE";$("camRec").style.display=why?"none":"block"}
function camPull(){
 if(CAM.id<0||CAM.busy){return}
 CAM.busy=true;var id=CAM.id,t0=Date.now();
 fetch("/cam?id="+id+"&code="+encodeURIComponent(code),{cache:"no-store"}).then(function(r){
  var ct=r.headers.get("content-type")||"";
  if(r.ok&&ct.indexOf("image")===0){return r.blob().then(function(b){if(CAM.id!==id){return 0}var u=URL.createObjectURL(b),old=CAM.url;CAM.url=u;$("camImg").src=u;if(old){URL.revokeObjectURL(old)}camNo("");return 1})}
  return r.json().then(function(j){if(CAM.id===id){camNo(j.error||"error")}return 2},function(){if(CAM.id===id){camNo("error")}return 2});
 }).catch(function(){if(CAM.id===id){camNo("error")}return 2}).then(function(k){
  CAM.busy=false;if(CAM.id!==id){return}
  CAM.tk=setTimeout(camPull,k===1?Math.max(60,330-(Date.now()-t0)):1000);
 });
}
function camLoopAb(){var o=null;((last&&last.whisper&&last.whisper.abilities)||[]).forEach(function(a){if(a.name==="loop"){o=a}});return o}
function camUi(){
 var w=last&&last.whisper;$("camTr").textContent=w?Math.round(w.trace||0):"-";
 var a=camLoopAb(),b=$("camLoop");b.style.display=a?"block":"none";if(!a){return}
 b.disabled=!a.on||a.left>0;b.textContent=!a.on?"LOOP OFFLINE":(a.left>0?"LOOP RECHARGE "+a.left.toFixed(1)+"S":"LOOP THIS CAMERA // TRACE +"+a.cost);
}
function pad2(n){return(n<10?"0":"")+n}
setInterval(function(){if(CAM.id<0){return}var d=new Date();$("camTs").textContent=CAM.name+"  "+d.getFullYear()+"."+pad2(d.getMonth()+1)+"."+pad2(d.getDate())+"  "+pad2(d.getHours())+":"+pad2(d.getMinutes())+":"+pad2(d.getSeconds())},250);

function useAbility(a){
 if(a.target==="none"){send(a.name,"");return}
 if(armed&&armed.name===a.name){disarm();return}
 armed=a;clearTimeout(armT);armT=setTimeout(disarm,15000);vib(15);
 armUi();drawMap();pollMap();
}

function disarm(){if(!armed){return}armed=null;clearTimeout(armT);armUi();drawMap()}
function closePick(){disarm()}

var PICKTXT={enemy:"TAP AN ENEMY",terminal:"TAP A TERMINAL",camera:"TAP A CAMERA",point:"TAP A SPOT"};
function armUi(){
 Array.prototype.forEach.call($("abil").children,function(b){b.classList.toggle("armed",!!armed&&b.getAttribute("data-n")===armed.name)});
 $("mapBox").classList.toggle("armed",!!armed);
 var t=map&&(map.cameras||[]).some(onFloor)?"TAP A CAMERA TO WATCH":"SCHEMATIC // LIVE";
 if(armed){t=PICKTXT[armed.target]||"TAP THE MAP";if(map&&armed.target!=="point"&&!targets(armed).length){t="NO TARGETS ON HIS FLOOR"}}
 $("mapHint").textContent=t;
}

function targets(a){
 var m=map,out=[];if(!m||!a){return out}
 if(a.target==="enemy"){(m.enemies||[]).forEach(function(e){if(e.state!=="down"){out.push(e)}})}
 else if(a.target==="terminal"){(m.terminals||[]).forEach(function(t){if(!t.hacked){out.push(t)}})}
 else if(a.target==="camera"){(m.cameras||[]).forEach(function(c){if(c.state!=="off"&&c.state!=="looped"){out.push(c)}})}
 return out.filter(onFloor);
}

function mapOn(){return !!(last&&last.whisper)&&$("sIdle").classList.contains("show")&&!document.hidden}
function pollMap(){
 if(mapBusy||!mapOn()){return}
 mapBusy=true;
 api("/map").then(function(m){map=m;drawMap();drawDip();armUi()}).catch(function(){}).then(function(){mapBusy=false});
}

/* Grid dip (S4): the drones are blind while the power is out. The last three seconds also buzz, for the "three, two, one". */
var dipLast=-1,dipFull=60;
function drawDip(){
 var g=map&&map.grid,b=$("dip");b.classList.toggle("show",!!g);
 if(!g){dipLast=-1;return}
 var out=g.dip===undefined,t=Math.ceil(out?g.out:g.dip),soon=!out&&t<=3;
 b.classList.toggle("out",out);b.classList.toggle("soon",soon);
 $("dipTxt").textContent=out?"GRID DOWN // DRONES BLIND":"GRID DIP";
 $("dipSec").textContent=out&&!t?"":t;
 if(!out){if(g.dip>dipFull){dipFull=g.dip}$("dipFill").style.width=(100*g.dip/dipFull)+"%"}
 var key=out?0:(soon?Math.max(1,t):-1);
 if(key!==dipLast){if(key===0){vib(300)}else if(key>0){vib(60)}dipLast=key}
}

/* World (X forward/north, Y right/east) to SVG: x = Y, y = -X. UE yaw 0 = +X, 90 = +Y. */
function P(x,y){return [y,-x]}
function dir(yaw){var a=yaw*Math.PI/180;return [Math.sin(a),-Math.cos(a)]}
function wedge(o,cls,g){
 var p=P(o.x,o.y),r=o.range||0,h=o.cone||0;if(r<=0||h<=0){return}
 var d1=dir(o.yaw-h),d2=dir(o.yaw+h);
 var n=Math.min(o.near||0,r),q=function(d,k){return (p[0]+d[0]*k)+" "+(p[1]+d[1]*k)};
 if(n>0){el("path",{"class":"cone "+cls,d:"M"+q(d1,n)+"L"+q(d1,r)+"A"+r+" "+r+" 0 "+(h>90?1:0)+" 1 "+q(d2,r)+"L"+q(d2,n)+"A"+n+" "+n+" 0 "+(h>90?1:0)+" 0 "+q(d1,n)+"Z"},g);return}
 el("path",{"class":"cone "+cls,d:"M"+p[0]+" "+p[1]+"L"+(p[0]+d1[0]*r)+" "+(p[1]+d1[1]*r)+"A"+r+" "+r+" 0 "+(h>90?1:0)+" 1 "+(p[0]+d2[0]*r)+" "+(p[1]+d2[1]*r)+"Z"},g);
}
function label(x,y,txt,cls,g){var t=el("text",{x:x,y:y,"font-size":9*mapU,"class":cls||""},g);t.textContent=txt}

)CNHTML",
R"CNHTML(/* The map: NEAR = the ground around Kaelen, ZONE = everything on his floor. Zones lie above each other, so
   anything on another floor stays out. mapEdge: where the arrow of an off-screen target is, so it can be tapped. */
var NEARV=1900,FLOORZ=600,CAMUP=1300,mapWide=false,mapEdge={};
function onFloor(o){
 var p=map&&map.player;if(!p||o.z===undefined){return true}
 var dz=o.z-p.z;return dz>=-FLOORZ&&dz<=(o.det===undefined?FLOORZ:CAMUP);
}
function zoneBox(m){
 var b=null;
 function add(x,y,hx,hy){if(!b){b=[x-hx,y-hy,x+hx,y+hy];return}b=[Math.min(b[0],x-hx),Math.min(b[1],y-hy),Math.max(b[2],x+hx),Math.max(b[3],y+hy)]}
 (m.walls||[]).forEach(function(w){var a=w[4]*Math.PI/180,c=Math.abs(Math.cos(a)),s=Math.abs(Math.sin(a));add(w[0],w[1],w[2]*c+w[3]*s,w[2]*s+w[3]*c)});
 if(b&&m.player){add(m.player.x,m.player.y,300,300)}
 return b||m.bounds;
}
function drawMap(){
 var svg=$("map"),m=map;
 if(!mapOn()){return}
 svg.innerHTML="";mapEdge={};
 if(!m||!m.bounds||m.bounds.length<4){svg.removeAttribute("viewBox");return}
 var rc=svg.getBoundingClientRect(),rw=Math.max(1,rc.width),rh=Math.max(1,rc.height),pl=m.player,wide=mapWide||!pl,vx,vy,vw,vh;
 if(wide){var bd=zoneBox(m);vx=bd[1];vy=-bd[2];vw=Math.max(1,bd[3]-bd[1]);vh=Math.max(1,bd[2]-bd[0])}
 else{var c0=P(pl.x,pl.y);vh=2*NEARV;vw=vh*rw/rh;vx=c0[0]-vw/2;vy=c0[1]-vh/2}
 svg.setAttribute("viewBox",vx+" "+vy+" "+vw+" "+vh);
 var u=Math.max(vw/rw,vh/rh);mapU=u;
 var walls=el("g",{"class":"walls"},svg),cones=el("g",{},svg),marks=el("g",{},svg),top=el("g",{},svg);
 (m.walls||[]).forEach(function(w){var p=P(w[0],w[1]);el("rect",{x:p[0]-w[3],y:p[1]-w[2],width:2*w[3],height:2*w[2],transform:"rotate("+w[4]+" "+p[0]+" "+p[1]+")"},walls)});
 /* While an ability is armed, only its targets stay bright. */
 var aim=!!armed&&armed.target!=="point",tg=aim?targets(armed):[];
 function lit(o){return !aim||tg.indexOf(o)>=0}
 function grp(o){return el("g",{"class":lit(o)?"":"faint"},marks)}
 function on(list){return (list||[]).filter(onFloor)}
 if(!wide){on(m.hides).forEach(function(h){var p=P(h.x,h.y);el("rect",{"class":"hide"+(h.busy?" busy":""),x:p[0]-5*u,y:p[1]-5*u,width:10*u,height:10*u},grp(h))})}
 on(m.doors).forEach(function(d){var p=P(d.x,d.y),q=dir(d.yaw+90),l=wide?10*u:Math.max(10*u,200);el("line",{"class":"door"+(d.open?" open":""),x1:p[0]-q[0]*l,y1:p[1]-q[1]*l,x2:p[0]+q[0]*l,y2:p[1]+q[1]*l},grp(d))});
 on(m.terminals).forEach(function(t){if(t.hacked){return}var p=P(t.x,t.y),s=6*u;el("polygon",{"class":"term",points:p[0]+","+(p[1]-s)+" "+(p[0]+s)+","+p[1]+" "+p[0]+","+(p[1]+s)+" "+(p[0]-s)+","+p[1]},grp(t))});
 on(m.cameras).forEach(function(c){
  var p=P(c.x,c.y),f=lit(c),g=grp(c),hot=c.state==="alert"||c.state==="suspicious",t=(c.name||"").replace(/^CAM-/,"");
  if(c.state!=="off"&&(!wide||hot)){wedge(c,"eye "+c.state+(f?"":" faint"),cones)}
  el("rect",{"class":"cam "+c.state,x:p[0]-5*u,y:p[1]-5*u,width:10*u,height:10*u},g);
  if(c.state==="looped"){t="LOOP "+Math.ceil(c.left||0)}else if(c.state==="suspicious"){t=(c.det||0)+"%"}else if(c.state==="alert"){t="ALARM"}else if(wide&&!(aim&&f)){t=""}
  if(t){label(p[0]+9*u,p[1]+4*u,t,c.state==="alert"?"red":"",g)}
  if(c.id===CAM.id){el("circle",{"class":"tgt",cx:p[0],cy:p[1],r:12*u},g)}
 });
 on(m.enemies).forEach(function(e){
  var p=P(e.x,e.y),d=dir(e.yaw),n=[-d[1],d[0]],g=grp(e);
  if(e.state!=="down"&&e.state!=="off"&&(!wide||e.state!=="patrol")){wedge(e,e.state+(lit(e)?"":" faint"),cones)}
  if(e.type==="searchlight"){
   var a=7*u;[[1,1],[1,-1]].forEach(function(k){el("line",{"class":"drone "+e.state,x1:p[0]-a*k[0],y1:p[1]-a*k[1],x2:p[0]+a*k[0],y2:p[1]+a*k[1]},g)});
   el("circle",{"class":"drone "+e.state,cx:p[0],cy:p[1],r:5*u},g);
  }else{
   var tip=[p[0]+d[0]*11*u,p[1]+d[1]*11*u],l=[p[0]-d[0]*6*u+n[0]*7*u,p[1]-d[1]*6*u+n[1]*7*u],r=[p[0]-d[0]*6*u-n[0]*7*u,p[1]-d[1]*6*u-n[1]*7*u];
   el("polygon",{"class":"foe "+e.state,points:tip.join(",")+" "+l.join(",")+" "+r.join(",")},g);
  }
  if(e.pinged){el("circle",{"class":"ping",cx:p[0],cy:p[1],r:15*u},g)}
 });
 if(pl){
  var pp=P(pl.x,pl.y),hd=dir(pl.yaw);
  el("circle",{"class":"halo",cx:pp[0],cy:pp[1],r:11*u},top);
  el("line",{"class":"head",x1:pp[0],y1:pp[1],x2:pp[0]+hd[0]*16*u,y2:pp[1]+hd[1]*16*u},top);
  el("circle",{"class":"me"+(pl.hidden?" hid":""),cx:pp[0],cy:pp[1],r:6*u},top);
 }
 tg.forEach(function(o){var p=P(o.x,o.y);el("circle",{"class":"tgt",cx:p[0],cy:p[1],r:16*u},top)});
 if(!wide){on((m.enemies||[]).concat(m.cameras||[],aim?tg:[])).forEach(function(o){
  var red=o.state==="alert"||o.state==="search";if(red||tg.indexOf(o)>=0){edge(o,red,vx,vy,vw,vh,u,top)}
 })}
 if(tapMark&&Date.now()-tapMark.t<1200){var tp=P(tapMark.x,tapMark.y),k=9*u;el("line",{"class":"mark",x1:tp[0]-k,y1:tp[1],x2:tp[0]+k,y2:tp[1]},top);el("line",{"class":"mark",x1:tp[0],y1:tp[1]-k,x2:tp[0],y2:tp[1]+k},top)}
}

/* Off the screen: an arrow on the border with the distance in metres. Only for who hunts Kaelen and for the armed ability's targets. */
function edge(o,red,vx,vy,vw,vh,u,g){
 var p=P(o.x,o.y);if(mapEdge[o.id]||(p[0]>vx&&p[0]<vx+vw&&p[1]>vy&&p[1]<vy+vh)){return}
 var dx=p[0]-vx-vw/2,dy=p[1]-vy-vh/2,L=Math.sqrt(dx*dx+dy*dy),a=dx/L,b=dy/L;
 var k=Math.min((vw/2-11*u)/Math.max(1e-6,Math.abs(a)),(vh/2-11*u)/Math.max(1e-6,Math.abs(b))),x=vx+vw/2+a*k,y=vy+vh/2+b*k;
 mapEdge[o.id]={x:-y,y:x};
 el("polygon",{"class":"edge"+(red?" red":""),points:[[x+a*8*u,y+b*8*u],[x-a*4*u-b*7*u,y-b*4*u+a*7*u],[x-a*4*u+b*7*u,y-b*4*u-a*7*u]].map(function(v){return v.join(",")}).join(" ")},g);
 var t=el("text",{x:x-a*20*u,y:y-b*15*u+3*u,"font-size":9*u,"text-anchor":"middle","class":red?"red":""},g);t.textContent=Math.round(L/100)+"M";
}

function mapTap(ev){
 if(!map){return}
 if(!armed){
  var cs=$("map"),cm=cs.getScreenCTM();if(!cm){return}
  var cp=cs.createSVGPoint();cp.x=ev.clientX;cp.y=ev.clientY;
  var cq=cp.matrixTransform(cm.inverse()),cx=-cq.y,cy=cq.x,cb=null,cd=Infinity,cl=32*mapU;
  (map.cameras||[]).filter(onFloor).forEach(function(c){var dx=c.x-cx,dy=c.y-cy,d=dx*dx+dy*dy;if(d<cd){cd=d;cb=c}});
  if(cb&&cd<=cl*cl){ev.preventDefault();camOpen(cb)}
  return;
 }
 ev.preventDefault();
 var svg=$("map"),ctm=svg.getScreenCTM();if(!ctm){return}
 var pt=svg.createSVGPoint();pt.x=ev.clientX;pt.y=ev.clientY;
 var q=pt.matrixTransform(ctm.inverse()),wx=-q.y,wy=q.x,a=armed;
 if(a.target==="point"){tapMark={x:wx,y:wy,t:Date.now()};disarm();send(a.name,"&x="+Math.round(wx)+"&y="+Math.round(wy));return}
 var best=null,bd=Infinity;
 targets(a).forEach(function(o){var h=mapEdge[o.id]||o,dx=h.x-wx,dy=h.y-wy,d=dx*dx+dy*dy;if(d<bd){bd=d;best=o}});
 var lim=32*mapU;
 if(!best||bd>lim*lim){toast("NO TARGET THERE",true);return}
 disarm();send(a.name,"&target="+best.id);
}

function send(name,extra){
 vib(20);
 return api("/ability?name="+encodeURIComponent(name)+extra,"POST").then(function(r){
  if(r.ok){if(name!=="counter"){win(OKTXT[name]||"EXECUTED")}}else{toast(REASON[r.reason]||String(r.reason||"DENIED").toUpperCase(),true)}
  return r;
 }).catch(function(){toast("NO CARRIER",true)});
}

function shuffle(a){for(var i=a.length-1;i>0;i--){var j=Math.floor(Math.random()*(i+1)),t=a[i];a[i]=a[j];a[j]=t}return a}

/* sRev serves two cases: the reverse hack (Trace at 100) and the IDENTIFY scan, where a right code holds the Trace. */
function revText(scan){
 $("revStamp").textContent=scan?"IDENTIFY":"REVERSE TRACE";
 $("revHead").textContent=scan?"THEY ARE SCANNING KAELEN":"THEY ARE TRACING YOU";
 $("scBars").classList.toggle("show",scan);
}

function drawRev(w){
 revText(false);
 $("revTimer").textContent=Math.max(0,w.timer).toFixed(1);
 $("revSub").textContent="ENTER THE COUNTER-SIGNATURE";
 $("revPad").classList.remove("off");
 drawCode(w.code||"");
}

function drawScan(s){
 var c=s.whisper.scan,top=Math.max(1,c.limit*1.5),over=s.bpm>=c.limit;
 revText(true);
 $("revTimer").textContent=c.pct+"%";
 $("scPulse").style.width=Math.min(100,100*s.bpm/top)+"%";$("scPulse").classList.toggle("hot",over);
 $("scMark").style.left=(100*c.limit/top)+"%";
 $("scBpm").textContent=s.bpm;$("scBpm").classList.toggle("hot",over);
 var tr=s.whisper.trace,hot=tr>=70;
 $("scTrace").style.width=Math.min(100,tr)+"%";$("scTrace").classList.toggle("hot",hot);
 $("scTr").textContent=tr;$("scTr").classList.toggle("hot",hot);
 auSetTrace(tr/100);
 $("revSub").textContent=over?"TOO HIGH. TELL HIM TO BREATHE":(c.code?"ENTER THE CODE TO HOLD THE TRACE":"TRACE HELD "+c.hold.toFixed(1)+"S");
 $("revPad").classList.toggle("off",!c.code);
 drawCode(c.code||"");
}

function drawCode(code){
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

function revDraw(){var w=last&&last.whisper;if(!w){return}if(w.scan){drawScan(last)}else{drawRev(w)}}

function revPress(d){
 if(!revKey||revIn.length>=revKey.length){return}
 revIn+=d;vib(12);buildRevPad();
 revDraw()
 if(revIn.length===revKey.length){
  var guess=revIn;
  send("counter","&arg="+guess).then(function(r){if(!r||!r.ok){revIn="";revDraw()}});
 }
}

function drawChips(seq,step){
 var c=$("chips");c.innerHTML="";
 (seq||[]).forEach(function(d,i){var e=document.createElement("div");e.className="chip"+(i<step?" done":(i===step?" cur":""));e.textContent=i<step?d:(i===step?"?":"\u2022");c.appendChild(e)});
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
$("auBtn").addEventListener("click",function(){
 if(AU.on&&!(AU.ctx&&AU.ctx.state==="running")){auUnlock();return}
 AU.on=!AU.on;localStorage.setItem("cnAudio",AU.on?"1":"0");if(!AU.on){auStop(false)}auUnlock();
});
$("auVol").value=Math.round(AU.vol*100);
$("auVol").addEventListener("input",function(){AU.vol=$("auVol").value/100;localStorage.setItem("cnVol",String(AU.vol));if(!AU.on){AU.on=true;localStorage.setItem("cnAudio","1")}auUnlock()});
document.addEventListener("pointerdown",function(){if(AU.on&&!(AU.ctx&&AU.ctx.state==="running")){auUnlock()}},true);
document.addEventListener("visibilitychange",function(){if(document.hidden){auStop(false);camShut()}});
auUi();
$("mapCancel").addEventListener("click",disarm);
$("lgBtn").addEventListener("click",function(){vib(10);closePick();lgShow(-1)});
$("lgClose").addEventListener("click",function(){if(LG.open>=0){lgShow(-1)}else{lgShut()}});
$("lgSubmit").addEventListener("click",lgSubmit);
$("lgClear").addEventListener("click",function(){var l=lgFind(LG.open);if(l){delete LG.fill[l.id];lgView(l)}});
$("lgSend").addEventListener("click",lgSend);
$("camClose").addEventListener("click",camShut);
$("camLoop").addEventListener("click",function(){if(CAM.id<0){return}var a=camLoopAb();if(a&&a.on&&!(a.left>0)){send("loop","&target="+CAM.id)}});
$("map").addEventListener("pointerdown",mapTap);
$("mapRange").addEventListener("click",function(){mapWide=!mapWide;$("mapRange").textContent=mapWide?"NEAR":"ZONE";drawMap()});
setInterval(pollMap,200);
window.addEventListener("resize",drawMap);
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
