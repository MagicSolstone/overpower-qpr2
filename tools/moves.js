"use strict";
// The Animations page: your own tricks and what the rider does on two wheels, in the air and so on. An animation is a few
// poses with times between them; tools/moves.py makes the game's files from it, src/decomp/moves_ext.c plays them.
// The rider is posed with the Rider pose page's stage and sliders (posing.js): the poses are the keys of "@move".

const MOVE_FILE="@move";
const SITUATIONS={wheelie:["Wheelie","On the back wheels"],two_wheels:["Two wheels, left","On the left wheels, the right side up"],two_wheels_right:["Two wheels, right","On the right wheels. Without one of its own it is the left one mirrored"],
  nose:["Nose down","On the front wheels"],air:["In the air","While jumping without a trick"],boost:["Boost","While the boost pushes"],still:["Standing still","After a moment without moving"]};
const noBike=()=>({tilt:0,turn:0,roll:0,up:0});
// Ready-made ones: what changes from sitting, pose by pose. Metres and degrees, as the sliders.
const wave=(x,y,t)=>({set:{handR:[x,y,-.1],lean:-4},time:t});
const READY={
  riding:[
    ["Stand up tall",["wheelie","nose","air","still","boost"],[{set:{hips:[.3,.1],back:4}}]],
    ["Lean way back",["wheelie","nose"],[{set:{hips:[.12,-.24],back:-12},time:.8},{set:{hips:[.17,-.28],back:-16},time:.8}]],
    ["One hand up",["wheelie","air","still","two_wheels","two_wheels_right"],[wave(.12,.62,.35),wave(.34,.58,.35)]],
    ["No hands",["wheelie","air","still"],[{set:{handL:[-.3,.42,-.12],handR:[.3,.42,-.12],back:-10},time:.5},{set:{handL:[-.32,.52,-.12],handR:[.32,.52,-.12],back:-12},time:.5}]],
    ["Hang off the high side",["two_wheels"],[{set:{side:.3,hips:[.05,-.04],lean:16},time:.7},{set:{side:.34,hips:[.02,-.04],lean:20},time:.7}]],
    ["Hang off the high side",["two_wheels_right"],[{set:{side:-.3,hips:[.05,-.04],lean:-16},time:.7},{set:{side:-.34,hips:[.02,-.04],lean:-20},time:.7}]],
    ["Stand on the pegs, one hand off",["two_wheels","two_wheels_right"],[{set:{hips:[.3,.05],handL:[-.32,.4,-.1]},time:.5},{set:{hips:[.33,.05],handL:[-.38,.46,-.1]},time:.5}]],
    ["Kick the feet out",["air","wheelie"],[{set:{footL:[-.22,.1,.2],footR:[.22,.1,.2]},time:.35},{set:{footL:[-.12,.2,-.1],footR:[.12,.2,-.1]},time:.35}]],
    ["Tuck in low",["boost","air"],[{set:{hips:[-.02,-.16],back:26,head:-24,elbowL:20,elbowR:20}}]],
    ["Look around",["still"],[{set:{bones:{4:[0,45,0]}},time:.7,stay:.8},{set:{bones:{4:[0,-45,0]}},time:1,stay:.8},{set:{},time:.7,stay:1.2}]],
    ["Dance",["still","air"],[{set:{hips:[.1,0],side:.08,lean:12,handL:[-.2,.55,0]},time:.35},{set:{hips:[.1,0],side:-.08,lean:-12,handR:[.2,.55,0]},time:.35}]]],
  tricks:[
    ["No hands",{steps:[{set:{hips:[.1,-.05],handL:[-.2,.3,-.2],handR:[.2,.3,-.2]},time:.25,through:true},{set:{hips:[.16,-.08],back:-14,handL:[-.42,.42,-.32],handR:[.42,.42,-.32]},time:.2}]}],
    ["Big wave",{steps:[{set:{hips:[.2,0],handR:[.1,.7,-.1]},time:.35},{set:{hips:[.2,0],handR:[.4,.62,-.1],lean:6},time:.22}],rock:0}],
    ["Lie back",{steps:[{set:{hips:[.04,.14],back:-60,handL:[-.12,.15,-.6],handR:[.12,.15,-.6]},time:.3,through:true},{set:{hips:[.04,.2],back:-112,head:30,handL:[-.3,-.1,-1.25],handR:[.3,-.1,-1.25],footL:[0,.25,.15],footR:[0,.25,.15]},time:.25}]}],
    ["Star jump",{steps:[{set:{hips:[.3,0],handL:[-.1,.35,-.15],handR:[.1,.35,-.15],footL:[-.1,.25,0],footR:[.1,.25,0]},time:.25,through:true},{set:{hips:[.6,-.05],handL:[-.5,.8,-.3],handR:[.5,.8,-.3],footL:[-.45,.5,0],footR:[.45,.5,0]},time:.25}]}],
    ["Kick it sideways",{steps:[{set:{hips:[-.05,.08],side:-.15},bike:{roll:18,turn:12},on:["handL","handR","footL","footR"],time:.25,through:true},{set:{hips:[-.05,.08],side:-.45,lean:-10,back:12},bike:{roll:30,turn:20},on:["handL","handR","footL","footR"],time:.22}]}],
    ["Spin it under you",{mode:"once",back:.3,steps:[{set:{hips:[.45,-.05],footL:[-.05,.6,.05],footR:[.05,.6,.05],handL:[-.2,.75,-.2],handR:[.2,.75,-.2]},bike:{turn:40},time:.3,through:true},{set:{hips:[.6,-.05],footL:[-.05,.72,.05],footR:[.05,.72,.05],handL:[-.3,.95,-.2],handR:[.3,.95,-.2]},bike:{turn:320},time:.55,through:true}]}],
    ["Barrel roll",{mode:"once",back:.25,steps:[{set:{hips:[.4,-.05],back:20,footL:[0,.6,0],footR:[0,.6,0],handL:[-.1,.6,-.2],handR:[.1,.6,-.2]},bike:{roll:30},time:.25,through:true},{set:{hips:[.62,-.05],back:20,footL:[0,.8,0],footR:[0,.8,0],handL:[-.15,.85,-.2],handR:[.15,.85,-.2]},bike:{roll:330},time:.6,through:true}]}]]};
let moves=null, move={kind:"riding",riding:"wheelie",tricks:"Superman"}, moveSpec=null, moveKept=null, moveUndo=[], moveRedo=[], moveTimer=0, moveTime=0;
const movesDirty=()=>!!moveSpec&&JSON.stringify(gather())!==moveKept||(!moveSpec&&moveKept!==null&&moveKept!=="null");
const moveName=()=>move[move.kind];
const niceTrick=n=>n.replace(/_/g," ");
const mineOf=(kind,name)=>moves&&moves.mine[kind][name];
function forgetMoves(){stopMove(); moves=null; moveSpec=null; moveKept=null; moveUndo=[]; moveRedo=[]}
const movesMark=()=>{if(movesDirty()) return "not saved"; const n=moves?Object.keys(moves.mine.riding).length+Object.keys(moves.mine.tricks).length:0; return n?n+" of yours":""};
async function openMoves(){
  if(movesDirty()&&moves){if(!pose){await loadPose()} if(!pose.files[MOVE_FILE]) putMove(moveSpec); poseSel={file:MOVE_FILE,key:Math.min(poseSel.key,pose.files[MOVE_FILE].keys-1)}; return}
  if(!pose||poseScope!==current&&poseScope!=="") await loadPose();
  moves=await api("/api/moves?vehicle="+encodeURIComponent(poseScope)); takeMove()}

// ---- the poses, as keys of "@move" -------------------------------------------------------------------
function keysOf(steps){
  const q=pose.parents.map((_,b)=>steps.map(s=>[...s.q[b]])), p=pose.parents.map((_,b)=>steps.map(s=>b?[...pose.rest[b]]:[...s.p]));
  return {keys:steps.length,frames:steps.length,flag:0,quaternions:q,positions:p,original:copyKeys(q),originalPositions:copyKeys(p),start:{q:copyKeys(q),p:copyKeys(p)},dirty:false,changed:false}}
function gather(){ // the animation as it is now, with the poses as they stand
  const F=pose&&pose.files[MOVE_FILE]; if(!moveSpec||!F) return moveSpec;
  if(F.keys===moveSpec.steps.length) moveSpec.steps.forEach((s,i)=>{s.q=F.quaternions.map(r=>r[i].map(v=>+v.toFixed(6))); s.p=F.positions[0][i].map(v=>+v.toFixed(5))}); return moveSpec}
function putMove(spec,step=0){ // spec becomes what is on the page
  poseMove={}; poseEvery=false; moveSpec=spec; const steps=spec?spec.steps:[{q:moves.seat.q,p:moves.seat.p}];
  pose.files[MOVE_FILE]=keysOf(steps); poseSel={file:MOVE_FILE,key:clampTo(step,0,steps.length-1)}; if(spec) moveTime=arrivals()[poseSel.key]}
function takeMove(){ // the one that is kept
  const kept=mineOf(move.kind,moveName()); putMove(kept?copyOf(kept):null); moveKept=kept?JSON.stringify(gather()):null; moveUndo=[]; moveRedo=[]}
const movePlace=()=>JSON.stringify({spec:gather(),step:poseSel.key});
function keepMove(){moveUndo.push(movePlace()); moveRedo=[]; if(moveUndo.length>60) moveUndo.shift()}
function stepMove(from,to){ // the last one that is not the same as what is there now (choosing another pose is no change)
  const now=movePlace(), spec=JSON.stringify(gather()); let was; while((was=from.pop())&&JSON.stringify(JSON.parse(was).spec)===spec); if(was){to.push(now); const s=JSON.parse(was); putMove(s.spec,s.step)}}
const undoMove=()=>stepMove(moveUndo,moveRedo), redoMove=()=>stepMove(moveRedo,moveUndo);
function moveFrom(set){ // a pose, as changes to sitting
  const m={...noPose(),...copyOf(set||{})}, was=[poseHeld,poseSel]; pose.files["@one"]=keysOf([moves.seat]); poseHeld=true; applyMove("@one",0,m); poseHeld=was[0];
  const F=pose.files["@one"]; delete pose.files["@one"]; return {q:F.quaternions.map(r=>r[0]),p:F.positions[0][0]}}
function holdPose(at,bike,limbs){ // hands on the bars, feet on the pegs, where the vehicle has them when it is moved like this
  const {q,up}=bikeTurn(bike)||{q:[0,0,0,1],up:0}; pose.files["@seat"]=keysOf([moves.seat]); const P=poseJoints("@seat",0), R=lastRot; pose.files["@one"]=keysOf([at]);
  for(const n of limbs){const bones=LIMBS[n].bones, end=bones[2], to=vsub(vadd(qrot(q,vadd(P[end],RIDER_ANCHOR)),[0,up,0]),RIDER_ANCHOR); reach("@one",0,bones,to,0,qmulP(q,R[end]))}
  const F=pose.files["@one"]; delete pose.files["@one"]; delete pose.files["@seat"]; return {q:F.quaternions.map(r=>r[0]),p:F.positions[0][0]}}
const newStep=s=>({...(s.on?holdPose(moveFrom(s.set),{...noBike(),...s.bike},s.on):moveFrom(s.set)),time:s.time||.35,stay:s.stay||0,through:!!s.through,...(move.kind==="tricks"?{bike:{...noBike(),...s.bike}}:{})});
function readyMove(made){const steps=made.steps.map(newStep), n=moveName(), info=move.kind==="tricks"&&moves.tricks.find(t=>t.name===n);
  return move.kind==="riding"?{steps}:{steps,mode:made.mode||"hold",rock:made.rock===undefined?steps.length-1:made.rock,back:made.back||.3,title:made.title||"",points:info.points,hold:info.hold,level:info.level}}
function sameMoveAs(got){ // a move from the server (the game's own poses, or one of yours) as a new one here
  const info=move.kind==="tricks"&&moves.tricks.find(t=>t.name===moveName()), steps=got.steps.map(s=>({...s,...(info?{bike:s.bike||noBike()}:{})}));
  return info?{title:"",back:.3,points:info.points,hold:info.hold,level:info.level,...got,steps,rock:got.rock===undefined?steps.length-1:got.rock}:{steps}}

// ---- times: the same as moves.py --------------------------------------------------------------------
const slerp=(a,b,t)=>{let d=a[0]*b[0]+a[1]*b[1]+a[2]*b[2]+a[3]*b[3]; const s=d<0?-1:1; d=Math.min(Math.abs(d),1); let x=1-t, y=t; if(d<.9995){const w=Math.acos(d), n=Math.sin(w); x=Math.sin((1-t)*w)/n; y=Math.sin(t*w)/n} const o=a.map((v,i)=>v*x+s*b[i]*y), l=Math.hypot(...o)||1; return o.map(v=>v/l)};
const easedAt=(t,a,b)=>((a+b-2)*t+3-2*a-b)*t*t+a*t;
function moveStops(spec){
  const trick=move.kind==="tricks", n=spec.steps.length, out=[]; let now=0, rock=null; if(trick) out.push({t:0,q:moves.seat.q,p:moves.seat.p,bike:noBike(),go:0});
  spec.steps.forEach((s,i)=>{if(trick||i) now+=s.time; const held=trick&&spec.mode==="hold"&&i===n-1; let go=s.through&&!s.stay&&!held?1:0; if(trick&&spec.mode==="hold"&&i===spec.rock){rock=now; go=0}
    const at={q:s.q,p:s.p,bike:s.bike||noBike(),go,step:i}; out.push({t:now,...at}); if(s.stay&&!held){now+=s.stay; out.push({t:now,...at,go:0})}});
  if(trick&&spec.mode==="once"){const b=spec.steps[n-1].bike, near=v=>360*Math.round(v/360); out.push({t:now+spec.back,q:moves.seat.q,p:moves.seat.p,bike:{tilt:near(b.tilt),turn:near(b.turn),roll:near(b.roll),up:0},go:0})}
  else if(!trick&&n>1) out.push({...out[0],t:now+spec.steps[0].time});
  return {out,rock}}
const arrivals=()=>{const a=[]; for(const s of moveStops(gather()).out) if(s.step!==undefined&&a[s.step]===undefined) a[s.step]=s.t; return a};
function moveAt(stops,t){
  if(t<=stops[0].t) return stops[0];
  for(let i=1;i<stops.length;i++){const a=stops[i-1], b=stops[i]; if(t<b.t){const k=easedAt((t-a.t)/(b.t-a.t),a.go,b.go), mix=(x,y)=>x*(1-k)+y*k; return {q:a.q.map((q,j)=>slerp(q,b.q[j],k)),p:a.p.map((v,j)=>mix(v,b.p[j])),bike:Object.fromEntries(Object.keys(a.bike).map(n=>[n,mix(a.bike[n],b.bike[n])]))}}}
  return stops[stops.length-1]}
const bikeTurn=b=>b&&(b.tilt||b.turn||b.roll||b.up)?{q:eulerQ(b.tilt,b.turn,b.roll),up:b.up}:null;
const moveTurn=()=>moveSpec&&moveSpec.steps[poseSel.key]?bikeTurn(moveSpec.steps[poseSel.key].bike):null;
function showMoveAt(stops,t){const s=moveAt(stops,t), P=poseJoints(MOVE_FILE,0,s.q,s.p); V3.turned=bikeTurn(s.bike); showRider(P,lastRot)}
function stopMove(){if(moveTimer){cancelAnimationFrame(moveTimer); moveTimer=0} if(V3.turned&&!moveSpec) V3.turned=null}
function playedAt(spec,stops,rock,t){ // where in the animation the game is, t seconds after the start: held for a while, then let go
  const end=stops[stops.length-1].t; if(move.kind==="riding") return end?t%end:0; if(spec.mode==="once"){t%=end+.5; return Math.min(t,end)}
  const part=rock===null?0:end-rock, held=part>.01?Math.max(2,Math.round(.6/part))*2*part:.8, all=end+held+(part>.01?rock:end); t%=all+.4;
  if(t<end) return t; t-=end; if(t<held){if(!(part>.01)) return end; const k=t%(2*part); return k<part?end-k:end-2*part+k} t-=held; return Math.max(0,(part>.01?rock:end)-t)}

// ---- the page --------------------------------------------------------------------------------------------
async function sendMove(){
  moves=await api("/api/moves",{vehicle:poseScope,kind:move.kind,name:moveName(),move:gather()}); const at=poseSel.key; takeMove(); if(moveSpec){poseSel.key=Math.min(at,moveSpec.steps.length-1)}}
function drawMoves(main){
  if(!pose||!moves||!layout){Promise.all([layout?0:loadLayout(),openMoves()]).then(draw).catch(e=>say(e.message)); return}
  main.append(el("h2","","Animations"),el("p","note","What the rider does on a wheelie, on two wheels or in the air, and tricks of your own. Choose one, start from a ready-made one, then change its poses."));
  const page=el("div","tirepage"), left=el("div","tireview"), right=el("div","tireset"); page.append(left,right); main.append(page);
  const show=()=>{drawFigures(); strip()};
  poseBoth=posePair.move; poseStage(left,{busy:()=>moveTimer||!moveSpec,keep:keepMove,changed:()=>changed(),done:()=>{panels(); drawNav()},both:on=>{pairUp(on); panels()}});
  const bar=el("div","row"), play=el("button","","\u25b6 Play"), clock=el("span","lab",""), line=el("canvas"); play.id="playmove"; line.width=1000; line.height=74; line.style.cssText="width:100%;height:56px;display:block;touch-action:none;cursor:pointer;background:#12171c;border:1px solid #333b44;border-radius:8px;margin-top:8px";
  bar.append(play,clock); left.append(bar,line,el("div","note","The strip is time. Click a number to change that pose, drag it to make it come sooner or later."));
  const LEFT=40, wide=line.width-2*LEFT;
  const strip=()=>{const g=line.getContext("2d"); g.clearRect(0,0,line.width,line.height); play.disabled=!moveSpec; play.textContent=moveTimer?"\u25a0 Stop":"\u25b6 Play"; if(!moveSpec){clock.textContent=""; return}
    const {out,rock}=moveStops(gather()), end=Math.max(out[out.length-1].t,.05), x=t=>LEFT+wide*t/end; g.strokeStyle="#3a444f"; g.lineWidth=3; g.beginPath(); g.moveTo(x(0),34); g.lineTo(x(end),34); g.stroke();
    if(rock!==null&&end-rock>.01){g.strokeStyle="#7fb4ff"; g.lineWidth=5; g.beginPath(); g.moveTo(x(rock),34); g.lineTo(x(end),34); g.stroke()}
    g.font="600 18px 'Segoe UI',sans-serif"; g.textAlign="center"; g.textBaseline="middle"; g.fillStyle="#8d96a0"; if(move.kind==="tricks"){g.fillText("sit",x(0),62); if(moveSpec.mode==="once") g.fillText("sit",x(end),62)}
    arrivals().forEach((t,i)=>{const on=i===poseSel.key; g.beginPath(); g.arc(x(t),34,on?17:14,0,7); g.fillStyle=on?"#f5821f":"#33404d"; g.fill(); g.lineWidth=2; g.strokeStyle=on?"#ffd2a1":"#6aa9ff"; g.stroke(); g.fillStyle=on?"#111":"#fff"; g.fillText(i+1,x(t),35)});
    const at=x(Math.min(moveTime,end)); g.strokeStyle="#fff"; g.lineWidth=2; g.beginPath(); g.moveTo(at,4); g.lineTo(at,70); g.stroke(); clock.textContent=moveTime.toFixed(2)+" of "+end.toFixed(2)+" s"};
  const halt=()=>{if(moveTimer){stopMove(); moveTime=arrivals()[poseSel.key]||0; show()}};
  function start(){const spec=gather(), {out,rock}=moveStops(spec), t0=performance.now(); const step=now=>{if(!line.isConnected||!moveSpec){moveTimer=0; return} moveTime=playedAt(spec,out,rock,Math.max(0,now-t0)/1000); showMoveAt(out,moveTime); strip(); moveTimer=requestAnimationFrame(step)}; moveTimer=requestAnimationFrame(step); strip()}
  play.onclick=()=>moveTimer?halt():start();
  const pick=i=>{halt(); bakePose(); poseSel.key=i; moveTime=arrivals()[i]; panels(); show()};
  let grab=null;
  line.onpointerdown=e=>{if(!moveSpec) return; line.setPointerCapture(e.pointerId); const m=onCanvas(line,e), ts=arrivals(), end=Math.max(moveStops(gather()).out.at(-1).t,.05); let best=-1, near=26; ts.forEach((t,i)=>{const far=Math.abs(LEFT+wide*t/end-m[0]); if(far<near){near=far; best=i}});
    if(best<0){halt(); bakePose(); const {out}=moveStops(gather()); moveTime=clampTo((m[0]-LEFT)/wide,0,1)*end; showMoveAt(out,moveTime); strip(); return} pick(best); grab={i:best,from:m[0],time:moveSpec.steps[best].time,end,going:false}};
  line.onpointermove=e=>{if(!grab||!(move.kind==="tricks"||grab.i)) return; const by=(onCanvas(line,e)[0]-grab.from)/wide*grab.end; if(!grab.going&&Math.abs(by)<.02) return; if(!grab.going){grab.going=true; keepMove()} moveSpec.steps[grab.i].time=+clampTo(grab.time+by,.05,5).toFixed(2); moveTime=arrivals()[grab.i]; strip(); changed()};
  line.onpointerup=line.onpointercancel=()=>{const g=grab; grab=null; if(g&&g.going) panels()};
  function changed(){repose(); show(); state()}
  function state(){const d=movesDirty(), s=$("#savemove"), t=$("#movestate"); if(s) s.disabled=!d; Undo.paint(); if(t) t.textContent=stateText(); say(d?"Not saved yet":"")}
  const stateText=()=>movesDirty()?"Changed, not saved yet.":moveSpec?"Yours, saved for "+(poseScope||"every vehicle")+".":moves.shared[move.kind].includes(moveName())?"Every vehicle has one of yours. Choose Every vehicle above to change it.":move.kind==="riding"?"The game has no animation for this: the rider just sits.":"The game's own trick.";
  const slide=(p,label,get,set,lo,hi,step,show)=>{const l=el("label","slide"), r=el("input"), o=el("output"); r.type="range"; r.min=lo; r.max=hi; r.step=step; r.value=get(); let going=false; const paint=()=>o.textContent=show(get());
    r.oninput=()=>{if(!going){going=true; halt(); keepMove()} set(parseFloat(r.value)); paint(); changed()}; r.onchange=()=>{going=false; drawNav()}; paint(); l.append(el("span","",label),r,o); p.append(l)};
  const act=(label,fn,tip)=>{const b=el("button","",label); if(tip) b.title=tip; b.onclick=()=>{halt(); keepMove(); fn(); panels(); show(); state(); drawNav()}; return b};
  const may=()=>{if(!movesDirty()) return true; say("Save or undo these changes first."); return false};
  const sec=v=>v.toFixed(2)+" s", box=(p,label,on,set)=>{const l=el("label","row"), b=el("input"); b.type="checkbox"; b.checked=on; b.onchange=()=>{halt(); keepMove(); set(b.checked); panels(); show(); state()}; l.append(b,label); p.append(l)};
  const restep=fn=>{const s=copyOf(gather()); poseMove={}; let at=poseSel.key; at=fn(s.steps,at); if(s.rock!==undefined) s.rock=clampTo(s.rock,0,s.steps.length-1); putMove(s,at)};
  function panels(){
    const top=$("#main").scrollTop; right.textContent="";
    const what=el("div","panel"), kinds=el("div","row"); right.append(what); what.append(el("h4","","Which animation"),kinds);
    for(const [k,label] of [["riding","While riding"],["tricks","Tricks"]]){const b=el("button",move.kind===k?"on":"",label); b.onclick=()=>{if(move.kind===k||!may()) return; halt(); move.kind=k; takeMove(); panels(); show(); state()}; kinds.append(b)}
    if(move.kind==="riding"){const row=el("div","row"); for(const [k,[label,about]] of Object.entries(SITUATIONS)){const b=el("button",k===move.riding?"on":"",(mineOf("riding",k)?"\u25cf ":"")+label); b.title=about; b.onclick=()=>{if(k===move.riding||!may()) return; halt(); move.riding=k; takeMove(); panels(); show(); state()}; row.append(b)} what.append(row,el("p","note",SITUATIONS[move.riding][1]+"."))}
    else{const l=el("label","slide"), sel=el("select"); sel.id="whichtrick"; sel.style.gridColumn="2 / 4"; for(const t of [...moves.tricks].sort((a,b)=>a.level-b.level||a.points-b.points)){const m=mineOf("tricks",t.name); sel.append(new Option((m?"\u25cf ":"")+niceTrick(t.name)+(m&&m.title?" \u2192 "+m.title:"")+" (level "+t.level+")",t.name))}
      sel.value=move.tricks; sel.onchange=()=>{if(!may()){sel.value=move.tricks; return} halt(); move.tricks=sel.value; takeMove(); panels(); show(); state()}; l.append(el("span","","In place of"),sel); what.append(l,el("p","note","Yours is done with the same buttons as the trick it replaces."))}
    const who=el("label","slide"), sel=el("select"); sel.id="movefor"; sel.style.gridColumn="2 / 4"; sel.append(new Option("Every vehicle",""),new Option("Only "+current,current)); sel.value=poseScope; who.append(el("span","","For"),sel); what.append(who);
    sel.onchange=async()=>{if(!may()||poseUnsaved()){sel.value=poseScope; say("Save or undo these changes first."); return} halt(); poseScope=sel.value; animList=null; try{await loadPose(); moves=null; moveSpec=null; moveKept=null; await openMoves(); panels(); show(); state(); drawNav()}catch(e){say(e.message)}};
    const st=el("p","note",stateText()); st.id="movestate"; what.append(st);
    const ready=el("details","panel"), rows=el("div","row"); ready.append(el("summary","",moveSpec?"Start again from...":"Start from"),rows); ready.open=!moveSpec; right.append(ready);
    const use=(label,make,tip)=>rows.append(act(label,()=>putMove(make()),tip));
    if(move.kind==="riding"){for(const [label,where,steps] of READY.riding) if(where.includes(move.riding)) use(label,()=>readyMove({steps}))}
    else for(const [label,made] of READY.tricks) use(label,()=>readyMove({...made,title:label}));
    use("Just sitting",()=>readyMove({steps:[{set:{}}]}),"One pose, for you to change");
    const other=async(name,done)=>{try{const got=await api("/api/move-from?name="+encodeURIComponent(name)+"&vehicle="+encodeURIComponent(poseScope)); halt(); keepMove(); putMove(sameMoveAs(got)); panels(); show(); state(); drawNav()}catch(e){say(e.message)}};
    if(move.kind==="tricks"){const b=el("button","","The game's "+niceTrick(move.tricks)); b.title="Three poses out of the game's own animation"; b.onclick=()=>other(move.tricks); rows.append(b)}
    if(moves.shared[move.kind].includes(moveName())){const b=el("button","","Yours for every vehicle"); b.onclick=()=>other(move.kind+":"+moveName()); rows.append(b)}
    if(moveSpec) editing(); else drawFigures();
    const acts=el("div","row"), save=el("button","primary","Save animation"), undo=Undo.button(), go=el("button","","\u25b6 Try in game"), off=el("button","",move.kind==="riding"?"Remove it":"The game's trick again"); save.id="savemove"; go.id="trymove";
    save.disabled=!movesDirty(); off.disabled=!mineOf(move.kind,moveName()); go.disabled=!moveSpec; go.title=move.kind==="riding"?"A race in which the rider keeps doing it":"A race in which every jump does this trick";
    const keep=async()=>{halt(); try{say("Saving..."); await sendMove(); panels(); show(); drawNav(); state(); say("Saved for "+(poseScope||"every vehicle")+". In the game, quit to the menu and start a race."); return true}catch(e){say("Not saved: "+e.message)}};
    save.onclick=keep;
    go.onclick=async()=>{if(window.studioUnsaved()&&!await window.saveVehicle()) return; try{await api("/api/drive/"+encodeURIComponent(current),{show:move.kind==="tricks"?"trick:"+move.tricks:move.riding}); say("The game is starting with "+current+".")}catch(e){say(e.message)}};
    off.onclick=async()=>{if(!confirm("Take this animation away?")) return; halt(); try{moves=await api("/api/moves",{vehicle:poseScope,kind:move.kind,name:moveName(),move:null}); takeMove(); panels(); show(); state(); drawNav(); say("It is gone.")}catch(e){say(e.message)}};
    acts.append(save,undo,go,off); right.append(acts); $("#main").scrollTop=top}
  function editing(){
    const k=poseSel.key, s=moveSpec.steps[k], n=moveSpec.steps.length, trick=move.kind==="tricks", p=el("div","panel"), chips=el("div","row"); right.append(p); p.append(el("h4","","Poses"),chips);
    moveSpec.steps.forEach((_,i)=>{const b=el("button",i===k?"on":"","Pose "+(i+1)); b.onclick=()=>pick(i); chips.append(b)});
    const add=act("+ Add a pose",()=>restep((st,at)=>{st.splice(at+1,0,{...copyOf(st[at]),time:.35,stay:0}); return at+1}),"A copy of this pose, after it"); add.id="addpose"; add.disabled=n>=24; chips.append(add);
    const row=el("div","row"), del=act("Delete this pose",()=>restep((st,at)=>{st.splice(at,1); return Math.max(0,at-1)})), sooner=act("\u2190 Earlier",()=>restep((st,at)=>{[st[at-1],st[at]]=[st[at],st[at-1]]; return at-1})), later=act("Later \u2192",()=>restep((st,at)=>{[st[at+1],st[at]]=[st[at],st[at+1]]; return at+1}));
    const swap=act("Swap left and right",()=>restep((st,at)=>{const o=st[at], q=o.q.map((_,b)=>{const v=o.q[b>=7&&b<=14?b+8:b>=15&&b<=22?b-8:b>=23&&b<=26?b+4:b>=27?b-4:b]; return [v[0],-v[1],-v[2],v[3]]}); st[at]={...o,q,p:[-o.p[0],o.p[1],o.p[2]]}; return at}));
    del.disabled=n<2; sooner.disabled=!k; later.disabled=k===n-1; row.append(sooner,later,swap,del); p.append(row);
    if(trick||n>1) slide(p,k||trick?"Time to get here":"Time back to here",()=>s.time,v=>{s.time=v; moveTime=arrivals()[k]},.05,2,.05,sec);
    const held=trick&&moveSpec.mode==="hold"&&k===n-1;
    if(!held&&(trick||n>1)){slide(p,"Stay here",()=>s.stay,v=>s.stay=v,0,2,.05,sec); if(!s.stay) box(p,"Keep moving through this pose, without a stop",s.through,v=>s.through=v)}
    if(!trick) p.append(el("p","note",n>1?"It goes round: after the last pose comes the first again.":"One pose: the rider holds it. Add another and it moves between them."));
    if(trick){const h=el("div","panel"), way=el("div","row"); h.append(el("h4","","The trick"),way); right.append(h);
      for(const [m,label] of [["hold","Hold while the button is down"],["once","Do it once"]]){const b=act(label,()=>{moveSpec.mode=m}); if(moveSpec.mode===m) b.className="on"; way.append(b)}
      if(moveSpec.mode==="hold"&&n>1){const l=el("label","slide"), r=el("select"); r.style.gridColumn="2 / 4"; r.append(new Option("Hold the last pose still",n-1)); for(let i=n-2;i>=0;i--) r.append(new Option("Go back and forth between pose "+(i+1)+" and "+n,i)); r.value=moveSpec.rock; r.onchange=()=>{halt(); keepMove(); moveSpec.rock=+r.value; panels(); show(); state()}; l.append(el("span","","While held"),r); h.append(l)}
      if(moveSpec.mode==="once") slide(h,"Time to sit down",()=>moveSpec.back,v=>moveSpec.back=v,.05,1.5,.05,sec); else h.append(el("p","note","Letting go plays it backward to the seat."));
      const nm=el("label","slide"), ni=el("input"); ni.id="trickname"; ni.style.gridColumn="2 / 4"; ni.maxLength=24; ni.placeholder=niceTrick(move.tricks); ni.value=moveSpec.title; ni.onfocus=()=>keepMove(); ni.oninput=()=>{moveSpec.title=ni.value; state()}; nm.append(el("span","","Name"),ni); h.append(nm);
      slide(h,"Points",()=>moveSpec.points,v=>moveSpec.points=v,250,20000,250,v=>v); slide(h,"Points for holding",()=>moveSpec.hold,v=>moveSpec.hold=v,0,1000,10,v=>v); slide(h,"Level it takes",()=>moveSpec.level,v=>moveSpec.level=v,1,7,1,v=>v);
      const v=el("div","panel"); v.append(el("h4","","The vehicle in this pose")); right.append(v); const b=s.bike; slide(v,"Turn",()=>b.turn,x=>b.turn=x,-720,720,5,deg); slide(v,"Roll",()=>b.roll,x=>b.roll=x,-720,720,5,deg); slide(v,"Tilt",()=>b.tilt,x=>b.tilt=x,-720,720,5,deg); slide(v,"Up",()=>b.up,x=>b.up=x,-.5,1,.01,cm);
      const zero=act("As it was",()=>{Object.assign(b,noBike())}); const zr=el("div","row"), hold=(label,limbs)=>act(label,()=>restep((st,at)=>{Object.assign(st[at],holdPose(st[at],st[at].bike,limbs)); return at}),"Where the vehicle has them in this pose"); zr.append(hold("Hands on the bars",["handL","handR"]),hold("Feet on the pegs",["footL","footR"]),zero); v.append(zr)}
    bodyPanels(right,slide,panels,changed)}
  panels(); Undo.page(()=>{panels(); show(); state()}); load3d().then(async()=>{await loadRiderModel(); show()}).catch(e=>say(e.message))}
