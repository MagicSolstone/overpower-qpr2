"use strict";
// Engine sound: this vehicle's own engine, made from a kind and a set of dials. What you hear here is made by the same
// steps as in the game (engine_sound.js, src/decomp/engine_sound.c). Shares vehicle_editor.html's variables.

const ENGINE_KINDS={
  fourstroke:["Four-stroke","The everyday ATV: one cylinder, a steady thump.",{}],
  twostroke:["Two-stroke","Small, angry and high. Rings and crackles.",{strokes:2,firing:85,growl:10,rasp:85,lumpy:25,air:25,pops:30,idle:2200,top:12500}],
  vtwin:["V-twin","Two cylinders that never fire evenly.",{cylinders:2,firing:90,growl:80,rasp:30,lumpy:75,air:10,pops:35,idle:1000,top:7000}],
  racefour:["Race four","Four cylinders that scream at the top.",{cylinders:4,firing:75,growl:25,rasp:70,lumpy:5,whine:12,air:30,pops:35,idle:1800,top:14000}],
  v8:["V8","A big car engine: a burble, then a roar.",{cylinders:8,firing:90,growl:95,rasp:40,lumpy:55,air:15,pops:40,idle:750,top:6500}],
  diesel:["Diesel","Slow and heavy, with a clatter.",{cylinders:4,firing:70,growl:85,rasp:10,lumpy:15,knock:75,whine:14,air:30,pops:0,idle:700,top:3600}],
  tractor:["Old tractor","Two big cylinders, one bang at a time.",{cylinders:2,firing:95,growl:90,rasp:15,lumpy:55,knock:35,air:5,pops:45,idle:450,top:2200}],
  mower:["Lawn mower","A flat drone that hardly changes.",{firing:70,growl:35,rasp:45,lumpy:10,knock:20,air:20,pops:5,idle:1900,top:3800}],
  electric:["Electric","No bangs at all: a motor that sings with speed.",{firing:0,growl:0,rasp:0,lumpy:0,whine:80,air:14,pops:0,idle:200,top:9000}],
  turbine:["Turbine","A jet: whistle and a wall of air.",{firing:0,growl:0,rasp:0,lumpy:0,whine:45,air:90,pops:10,idle:3500,top:15000}]};
const ENGINE_GROUPS=[["The engine",[["cylinders","Cylinders","More cylinders: smoother and higher"],["strokes","Strokes","2: a bang every turn. 4: every other turn"],["idle","Idle speed","Turns a minute standing still"],["top","Top speed","Turns a minute flat out: higher is a higher note"]]],
  ["Exhaust",[["firing","Exhaust","How much of the bangs you hear. 0 for electric"],["growl","Rumble","Low and deep"],["rasp","Rasp","A torn, angry edge"],["lumpy","Uneven","Limps and burbles instead of running evenly"],["pops","Pops","Bangs when you let go of the throttle"]]],
  ["Machine",[["knock","Knock","The metal clatter of a diesel"],["whine","Whine","Gears, or an electric motor"],["air","Air","Intake, fan and wind"]]],
  ["Loudness",[["volume","Volume","100 is as loud as the game's own"],["recorded","Game's engine","Mixes the game's own engine sound in. Heard in the game, not here"]]]];
const ENGINE_USUAL=Object.fromEntries(ENGINE_DIALS.map(([key,usual])=>[key,usual]));
let engine=null, engineSpec=null, engineDirty=false;
const engineKind=key=>({kind:key,dials:{...ENGINE_USUAL,...ENGINE_KINDS[key][2]}});
async function loadEngine(){engine=await api("/api/engine/"+encodeURIComponent(current)); engineSpec=engine.spec?JSON.parse(JSON.stringify(engine.spec)):null; engineDirty=false}

// The sound itself: one made engine for the page, with a pedal.
const Rev=(()=>{
  let ctx=null, node=null, gain=null, making=null, revs=0, load=0, pedal=0, ride=null, on=false, timer=0, show=()=>{}, was=0;
  async function make(){ctx=new AudioContext({sampleRate:48000}); await ctx.audioWorklet.addModule("/engine_sound.js"); node=new AudioWorkletNode(ctx,"engine",{numberOfInputs:0,outputChannelCount:[1]}); gain=ctx.createGain(); gain.gain.value=0; node.connect(gain); gain.connect(ctx.destination)}
  function tick(){const now=performance.now(), dt=Math.min(.1,(now-was)/1000); was=now;
    if(ride){ride.t+=dt; const t=ride.t; // off the line, three gears, let go
      if(t<1) pedal=0; else if(t<6.4){pedal=1; const g=t-1, gear=g<1.6?0:g<3.4?1:2, from=[0,1.6,3.4][gear]; if(ride.gear!==gear){ride.gear=gear; if(gear) revs=.55} if(gear&&g-from<.12) pedal=0} else pedal=0;
      if(t>9.5) stop()}
    const want=pedal?1:.05, speed=pedal?(ride?.75:.9):.8; revs+=(want-revs)*(1-Math.exp(-dt*speed*(pedal?1.3:1.5))); load+=(pedal-load)*(1-Math.exp(-dt*14));
    if(node) node.port.postMessage({revs,load}); show(revs,load,on)}
  async function start(){try{making=making||make(); await making; await ctx.resume()}catch(e){making=null; throw new Error("this browser could not start the sound: "+e.message)}
    dials(); if(!on){on=true; was=performance.now(); gain.gain.setTargetAtTime(1,ctx.currentTime,.03); timer=setInterval(tick,16)}}
  function stop(){if(!on) return; on=false; ride=null; pedal=0; clearInterval(timer); gain.gain.setTargetAtTime(0,ctx.currentTime,.05); revs=.05; load=0; show(revs,load,false)}
  function dials(){if(node&&engineSpec) node.port.postMessage({dials:engineSpec.dials})}
  return {start,stop,dials,pedal(v){pedal=v; ride=null},async ride(){await start(); revs=.05; ride={t:0,gear:0}},get on(){return on},set show(f){show=f; f(revs,load,on)}}})();

// A dial: drag up and down, scroll, or the arrow keys; double-click for the usual value.
function knob(label,about,value,low,high,step,text,usual,change){
  const box=el("div","knob"), face=el("div","knobface"), out=el("output"), name=el("span","",label); let v=value;
  const log=high/low>=20&&low>0, at=x=>log?Math.log(x/low)/Math.log(high/low):(x-low)/(high-low), from=t=>log?low*Math.pow(high/low,t):low+(high-low)*t;
  face.tabIndex=0; face.setAttribute("role","slider"); face.setAttribute("aria-label",label); face.setAttribute("aria-valuemin",low); face.setAttribute("aria-valuemax",high); box.title=about+". Drag up or down; double-click puts it back";
  const paint=()=>{const t=at(v); face.style.setProperty("--turn",(-135+270*t)+"deg"); face.style.setProperty("--fill",(270*t)+"deg"); out.textContent=text(v); face.setAttribute("aria-valuenow",v); face.setAttribute("aria-valuetext",text(v))};
  const set=x=>{x=Math.min(high,Math.max(low,Math.round(x/step)*step)); if(x===v) return; v=x; paint(); change(v)};
  let down=null; face.onpointerdown=e=>{e.preventDefault(); face.focus(); face.setPointerCapture(e.pointerId); down=[e.clientX,e.clientY,at(v)]};
  face.onpointermove=e=>{if(down) set(from(Math.min(1,Math.max(0,down[2]+(down[1]-e.clientY+e.clientX-down[0])/180))))}; face.onpointerup=face.onpointercancel=()=>down=null;
  const by=n=>set(high-low<=12*step?v+n*step:from(Math.min(1,Math.max(0,at(v)+n*.02)))); face.ondblclick=()=>set(usual);
  face.onkeydown=e=>{const n={ArrowUp:1,ArrowRight:1,ArrowDown:-1,ArrowLeft:-1,PageUp:5,PageDown:-5}[e.key]; if(n){e.preventDefault(); by(n)} else if(e.key==="Home"||e.key==="End"){e.preventDefault(); set(e.key==="Home"?low:high)}};
  face.addEventListener("wheel",e=>{if(document.activeElement!==face) return; e.preventDefault(); by(e.deltaY<0?1:-1)},{passive:false});
  paint(); box.append(face,out,name); return box}

function engineChanged(){engineDirty=!same(engineSpec,engine.spec); say(engineDirty?"Not saved yet":""); Rev.dials(); for(const b of document.querySelectorAll("[data-saveengine]")) b.disabled=!engineDirty}
function drawEngine(main){
  if(!engine){loadEngine().then(draw).catch(e=>say(e.message)); return}
  const redo=()=>{const top=main.scrollTop; draw(); $("#main").scrollTop=top}, hear=()=>Rev.start().catch(e=>say(e.message));
  main.append(el("h2","","Engine sound"),el("p","note","An engine for "+current+" only: other vehicles keep theirs. Pick a kind, press the pedal to hear it, then turn the dials."));
  const cards=el("div","tirecards engines"); main.append(cards); const on=engineSpec?engineSpec.kind:"";
  const card=(key,label,about,go)=>{const b=el("button","tirecard"+(on===key?" on":"")); b.append(el("b","",label),el("small","",about)); b.setAttribute("aria-pressed",on===key); b.onclick=go; cards.append(b)};
  card("","The game's","The recording every vehicle shares.",()=>{Rev.stop(); engineSpec=null; redo(); engineChanged()});
  for(const [key,[label,about]] of Object.entries(ENGINE_KINDS)) card(key,label,about,()=>{engineSpec=engineKind(key); redo(); engineChanged(); hear()});
  if(engineSpec){
    const bar=el("div","panel revbar"), pedal=el("button","primary pedal","Hold to rev"), ride=el("button","","Test ride"), quiet=el("button","","Stop"), dial=el("div","revs"), fill=el("i"), read=el("output");
    dial.append(fill); bar.append(pedal,ride,quiet,dial,read); main.append(bar);
    const press=v=>e=>{if(v&&e.button>0) return; if(v){if(e.pointerId!==undefined) pedal.setPointerCapture(e.pointerId); hear()} Rev.pedal(v)};
    pedal.onpointerdown=press(1); pedal.onpointerup=pedal.onpointercancel=press(0); pedal.onkeydown=e=>{if((e.key===" "||e.key==="Enter")&&!e.repeat){e.preventDefault(); hear(); Rev.pedal(1)}}; pedal.onkeyup=e=>{if(e.key===" "||e.key==="Enter"){e.preventDefault(); Rev.pedal(0)}}; pedal.onblur=()=>Rev.pedal(0);
    ride.onclick=()=>Rev.ride().catch(e=>say(e.message)); quiet.onclick=()=>Rev.stop();
    Rev.show=(revs,load,going)=>{fill.style.width=Math.round(revs*100)+"%"; const d=engineSpec&&engineSpec.dials; read.textContent=d?(going?Math.round((d.idle+(Math.max(d.top,d.idle*1.2)-d.idle)*revs)/50)*50+" rpm":"off"):""; quiet.disabled=!going};
    const board=el("div","dialboard"); main.append(board);
    for(const [title,dials] of ENGINE_GROUPS){const p=el("div","panel"), row=el("div","knobs"); p.append(el("h4","",title),row); board.append(p);
      for(const [key,label,about] of dials){const [,,low,high]=ENGINE_DIALS.find(d=>d[0]===key), base=ENGINE_KINDS[engineSpec.kind]?engineKind(engineSpec.kind).dials[key]:ENGINE_USUAL[key];
        const text=key==="idle"||key==="top"?v=>v+" rpm":key==="cylinders"||key==="strokes"?String:v=>v+"%";
        row.append(knob(label,about,engineSpec.dials[key],low,high,key==="idle"||key==="top"?50:key==="strokes"?2:1,text,base,v=>{engineSpec.dials[key]=v; engineChanged()}))}}
  } else main.append(el("p","note","This vehicle uses the game's engine sound. Pick a kind above to give it its own."));
  const acts=el("div","row"), save=el("button","primary","Save engine"); save.dataset.saveengine=""; save.disabled=!engineDirty; save.onclick=saveEngine; acts.append(save);
  if(engineDirty){const back=el("button","","Back to what is saved"); back.onclick=async()=>{await loadEngine(); redo(); Rev.dials(); say("")}; acts.append(back)}
  if(engineSpec&&ENGINE_KINDS[engineSpec.kind]&&!same(engineSpec.dials,engineKind(engineSpec.kind).dials)){const again=el("button","","All dials back to "+ENGINE_KINDS[engineSpec.kind][0]); again.onclick=()=>{engineSpec=engineKind(engineSpec.kind); redo(); engineChanged()}; acts.append(again)}
  main.append(acts)}
async function saveEngine(){
  try{say("Saving..."); const own=!!engineSpec; await api("/api/engine/"+encodeURIComponent(current),own?{spec:engineSpec}:{reset:true}); await loadEngine(); Undo.saved(); drawNav();
    const top=$("#main").scrollTop; draw(); $("#main").scrollTop=top; say(own?"Engine saved. Start the game to hear it.":"The game's engine sound is back on this vehicle.")}
  catch(e){say("Not saved: "+e.message)}}
