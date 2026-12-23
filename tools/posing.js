"use strict";
// The Rider pose page: how the rider sits, leans and does tricks on a vehicle. Hands, feet, hips, back and head are
// moved as things; arms and legs follow so that hands and feet stay where they are. Shares vehicle_editor.html's helpers.
//
// What the game uses (docs/animation-format.md, tested in races): of the riding files only keys 1 and 2 of leen_back and
// leen_forward: key 1 is the seat, the same in both, key 2 the full lean. Their last key and sit_up change nothing.

const STEPS={sit:{label:"Sitting",at:["leen_back",0]},back:{label:"Leaning back",at:["leen_back",1]},fwd:{label:"Leaning forward",at:["leen_forward",1]}};
const RIDING=["leen_back","leen_forward"];
const LIMBS={handL:{bones:[8,9,10],side:-1},handR:{bones:[16,17,18],side:1},footL:{bones:[27,28,29],side:-1},footR:{bones:[23,24,25],side:1}};
const HANDLES=[["hips",0,"Hips"],["back",3,"Back"],["head",5,"Head"],["handL",10,"Left hand"],["handR",18,"Right hand"],["elbowL",9,"Left elbow"],["elbowR",17,"Right elbow"],["footL",29,"Left foot"],["footR",25,"Right foot"],["kneeL",28,"Left knee"],["kneeR",24,"Right knee"]];
const noPose=()=>({hips:[0,0],side:0,back:0,lean:0,head:0,handL:[0,0,0],handR:[0,0,0],footL:[0,0,0],footR:[0,0,0],elbowL:0,elbowR:0,kneeL:0,kneeR:0,hipTurn:[0,0,0],twist:0,headTurn:0,headTilt:0,bones:{}});
// What dragging a dot does. A click on it goes to the next; its color says which it is, and a color means the same on every dot.
const WAYS={move:{colour:"#ffb040",label:"Move",about:"goes where you drag it"},swing:{colour:"#6fb0ff",label:"Swing",about:"leans or swings; hands and feet stay"},along:{colour:"#c58bff",label:"Take along",about:"goes where you drag it and takes the rest with it"},
  bend:{colour:"#ff7fb0",label:"Bend",about:"pull outward to bend the joint, push in to straighten it"},turn:{colour:"#63d98a",label:"Turn",about:"turns on the spot, the way you drag"}};
const DOT_WAYS={hips:["move","turn","along"],back:["swing","turn"],head:["swing","turn"],hand:["move","turn"],foot:["move","turn"],elbow:["swing","along","bend"],knee:["swing","along","bend"]};
const DOT_NOTE={"hips move":"Moves the hips. Hands and feet stay.","hips turn":"Turns the hips the way you drag. Hands and feet stay.","hips along":"Moves the whole rider, hands and feet too.","back swing":"Leans the back forward, backward or to a side.","back turn":"Twists the upper body left or right.",
  "head swing":"Nods the head, or tilts it to a side.","head turn":"Looks left, right, up or down.","hand move":"Moves the hand. The arm follows.","hand turn":"Turns the hand at the wrist.","foot move":"Moves the foot. The leg follows.","foot turn":"Turns the foot at the ankle.",
  "elbow swing":"Swings the elbow in or out. The hand stays.","elbow along":"Lifts the upper arm. The forearm and hand come along.","elbow bend":"Pull outward to bend the elbow, push in to straighten it.","knee swing":"Swings the knee in or out. The foot stays.","knee along":"Lifts the leg by the knee. The foot comes along.","knee bend":"Pull outward to bend the knee, push in to straighten it."};
const poseWay={}, dotKind=key=>key.replace(/[LR]$/,""), wayOf=key=>DOT_WAYS[dotKind(key)][poseWay[key]||0];
let poseDot="handR", posePair={pose:true,move:false};     // the dot clicked last; whether the other side does the same, on each of the two pages
// ready-made ways to sit, as changes to the game's: metres and degrees
const SEATS={
  chair:{label:"In a seat",about:"Upright, legs in front: for mowers, karts, trucks",far:.35,set:{hips:[-.15,-.05],back:-22,head:0,feet:[-.09,.13,.42],knees:-12}},
  upright:{label:"Upright",about:"Back straight",set:{back:-20}},
  low:{label:"Low",about:"Tucked behind the bars",set:{hips:[0,-.1],back:22,head:-22,elbows:25}},
  stand:{label:"Standing",about:"Up off the seat",set:{hips:[.27,.1],back:6}}};
let pose=null, poseSel={file:"leen_back",key:0}, poseScope=null, animList=null, poseStep="sit", poseMove={}, poseBoth=true, poseReach={}, poseSide="L", poseUndo=[], poseRedo=[], poseHeld=true, poseEvery=false, poseBone=2, poseMore=false, poseHover="", poseGrab="", poseAnim=0, keyAnim=0, lastRot=null, posePaint=()=>{};
const POSE_TITLE={leen_back:"Riding",leen_forward:"Riding",sit_up:"Riding"};
const isRiding=()=>RIDING.includes(poseSel.file);
const poseUnsaved=()=>!!pose&&Object.keys(pose.files).some(f=>f[0]!=="@"&&pose.files[f].dirty);     // "@move": the Animations page's own (moves.js)
const copyKeys=t=>t.map(r=>r.map(q=>[...q]));

async function loadAnim(name){ // one more animation: a trick, a crash, a celebration
  if(pose.files[name]) return;
  readyAnim((pose.files[name]=(await api("/api/pose?vehicle="+encodeURIComponent(poseScope||"")+"&file="+encodeURIComponent(name))).files[name]))}
function readyAnim(F){
  F.gameKeys=F.original[0].length; const grow=(rows,to)=>rows.map((r,b)=>{const o=r.map(q=>[...q]); while(o.length<to[b].length) o.push([...o[o.length-1]]); return o});
  F.original=grow(F.original,F.quaternions); F.originalPositions=grow(F.originalPositions,F.positions); F.start={q:copyKeys(F.quaternions),p:copyKeys(F.positions)}; F.dirty=false}
async function loadPose(who){ // who: a vehicle that is not open yet
  if(who) poseScope=who; else if(poseScope===null||(poseScope!==""&&poseScope!==current)) poseScope=current||"";
  pose=await api("/api/pose?vehicle="+encodeURIComponent(poseScope)); for(const f in pose.files) readyAnim(pose.files[f]);
  if(!pose.files[poseSel.file]) poseSel={file:"leen_back",key:0}; poseMove={}; poseUndo=[]; poseRedo=[]}

// ---- the skeleton --------------------------------------------------------------------------------
function poseJoints(f,k,Q,root){ // where every bone is (Q and root: something between two keys instead)
  const F=pose.files[f], P=[], R=[], n=pose.parents.length, last=F.original[0].length-1, onTop=(F.flag&1)===1&&k<last;
  // A file with the flag holds changes on top of a pose of the game's own: a rotation is the key's first, then that pose's.
  for(let b=0;b<n;b++){const par=pose.parents[b], q=Q?Q[b]:F.quaternions[b][k], own=onTop?qmulP(q,F.original[b][last]):q;
    if(par<0){const p=root||F.positions[b][k]; P[b]=onTop?p.map((v,i)=>v+F.originalPositions[b][last][i]):[...p]; R[b]=own}
    else{const o=qrot(R[par],pose.rest[b]); P[b]=[0,1,2].map(i=>P[par][i]+o[i]); R[b]=qmulP(R[par],own)}}
  lastRot=R; return P}
const angleQ=q=>{ // a turn as the three angles eulerQ takes
  const [x,y,z,w]=q, d=180/Math.PI, s=clampTo(2*(w*y-z*x),-1,1); return [Math.atan2(2*(w*x+y*z),1-2*(x*x+y*y))*d,Math.asin(s)*d,Math.atan2(2*(w*z+x*y),1-2*(y*y+z*z))*d].map(v=>+v.toFixed(3))};
const vsub=(a,b)=>[a[0]-b[0],a[1]-b[1],a[2]-b[2]], vadd=(a,b,k=1)=>[a[0]+b[0]*k,a[1]+b[1]*k,a[2]+b[2]*k], vdot=(a,b)=>a[0]*b[0]+a[1]*b[1]+a[2]*b[2], vlen=a=>Math.hypot(a[0],a[1],a[2]);
const vcross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]], vunit=a=>{const l=vlen(a)||1; return a.map(v=>v/l)};
const aroundAxis=(axis,deg)=>{const a=vunit(axis), s=Math.sin(deg*Math.PI/360); return [a[0]*s,a[1]*s,a[2]*s,Math.cos(deg*Math.PI/360)]};
function fromTo(a,b){a=vunit(a); b=vunit(b); const c=vcross(a,b), d=vdot(a,b); if(d<-.9999) return aroundAxis(Math.abs(a[0])<.9?vcross(a,[1,0,0]):vcross(a,[0,1,0]),180); const q=[...c,1+d], l=Math.hypot(...q); return q.map(v=>v/l)}
function turnBone(f,k,b,q){ // turn bone b, and all that hangs on it, by q as seen from outside
  poseJoints(f,k); const par=pose.parents[b], up=par<0?[0,0,0,1]:lastRot[par], row=pose.files[f].quaternions[b]; row[k]=qmulP(qmulP(qmulP(qconj(up),q),up),row[k]); const l=Math.hypot(...row[k]); row[k]=row[k].map(v=>v/l)}
function reach(f,k,[up,mid,end],to,swing,keep){ // the limb's end to a place; its middle joint stays on its side; keep: how the end is turned
  let P=poseJoints(f,k); const S=P[up], E=P[mid], W=P[end], a=vlen(vsub(E,S)), b=vlen(vsub(W,E)), way=vsub(to,S), far=clampTo(vlen(way),Math.abs(a-b)+.01,(a+b)*.998), dir=vunit(way);
  const was=vunit(vsub(W,S)); let out=vadd(vsub(E,S),was,-vdot(vsub(E,S),was)); out=qrot(fromTo(was,dir),out); out=vadd(out,dir,-vdot(out,dir)); if(vlen(out)<.004) out=vcross(dir,[1,0,0]); out=vunit(out); if(swing) out=qrot(aroundAxis(dir,swing),out);
  const along=(a*a+far*far-b*b)/(2*far), high=Math.sqrt(Math.max(0,a*a-along*along)), elbow=vadd(vadd(S,dir,along),out,high), hand=vadd(S,dir,far);
  turnBone(f,k,up,fromTo(vsub(E,S),vsub(elbow,S))); P=poseJoints(f,k); turnBone(f,k,mid,fromTo(vsub(P[end],P[mid]),vsub(hand,P[mid])));
  poseJoints(f,k); turnBone(f,k,end,qmulP(keep,qconj(lastRot[end])))}
function applyMove(f,k,m){ // one set of changes, on top of what key k is now
  const F=pose.files[f]; let P=poseJoints(f,k); const R=lastRot, held={}; for(const n in LIMBS){const e=LIMBS[n].bones[2]; held[n]={at:P[e],turned:R[e]}}
  F.positions[0][k]=vadd(F.positions[0][k],[m.side||0,m.hips[0],m.hips[1]]);
  if(m.hipTurn.some(v=>v)) turnBone(f,k,0,eulerQ(...m.hipTurn));
  if(m.twist){turnBone(f,k,1,aroundAxis([0,1,0],m.twist*.5)); turnBone(f,k,2,aroundAxis([0,1,0],m.twist*.5)); if(poseHeld) turnBone(f,k,4,aroundAxis([0,1,0],-m.twist*.5))}
  if(m.back){turnBone(f,k,1,aroundAxis([1,0,0],m.back*.6)); turnBone(f,k,2,aroundAxis([1,0,0],m.back*.4))}
  if(m.lean){turnBone(f,k,1,aroundAxis([0,0,1],-m.lean*.6)); turnBone(f,k,2,aroundAxis([0,0,1],-m.lean*.4)); if(poseHeld) turnBone(f,k,4,aroundAxis([0,0,1],m.lean*.5))}
  if(m.back&&poseHeld) turnBone(f,k,4,aroundAxis([1,0,0],-m.back*.6));               // the eyes stay on the road
  if(m.head) turnBone(f,k,4,aroundAxis([1,0,0],m.head));
  if(m.headTilt) turnBone(f,k,4,aroundAxis([0,0,1],-m.headTilt));
  if(m.headTurn) turnBone(f,k,4,aroundAxis([0,1,0],m.headTurn));
  const body=m.hips.some(v=>v)||m.side||m.back||m.lean||m.twist||m.hipTurn.some(v=>v), seen=f===poseSel.file&&k===poseSel.key;
  for(const n in LIMBS){const L=LIMBS[n], swing=m[n.replace("hand","elbow").replace("foot","knee")]*L.side; if(!m[n].some(v=>v)&&!swing&&!(body&&poseHeld)) continue;
    P=poseJoints(f,k); const from=poseHeld?held[n].at:P[L.bones[2]], to=vadd(from,m[n]); if(seen) poseReach[n]=to; reach(f,k,L.bones,to,swing,poseHeld?held[n].turned:lastRot[L.bones[2]])}
  for(const b in m.bones) F.quaternions[b][k]=qmulP(eulerQ(...m.bones[b]),F.quaternions[b][k])}
const stirred=m=>!!m&&JSON.stringify(m)!==JSON.stringify(noPose());
const moveKey=()=>isRiding()?poseStep:"key";
const moveNow=()=>poseMove[moveKey()]||(poseMove[moveKey()]=noPose());
function repose(){ // every key again, from what was loaded and the changes made since
  poseReach={};
  const again=(f,k,moves)=>{const F=pose.files[f]; for(let b=0;b<F.quaternions.length;b++){F.quaternions[b][k]=[...F.start.q[b][k]]; F.positions[b][k]=[...F.start.p[b][k]]} moves.filter(stirred).forEach(m=>applyMove(f,k,m))};
  if(isRiding()){for(const f of RIDING){again(f,0,[poseMove.sit]); again(f,1,[poseMove.sit,f==="leen_back"?poseMove.back:poseMove.fwd]); calmLean(f); pose.files[f].dirty=pose.files[f].reset||leanFar()!==1||[poseMove.sit,f==="leen_back"?poseMove.back:poseMove.fwd].some(stirred)}}
  else{const F=pose.files[poseSel.file], last=(F.flag&1)?F.frames:F.keys; for(let k=0;k<last;k++) if(poseEvery||k===poseSel.key) again(poseSel.file,k,[poseMove.key]); if(stirred(poseMove.key)) F.dirty=true}}
const leanFar=()=>poseMove.far===undefined?1:poseMove.far;
function calmLean(f){ // the full lean brought nearer to sitting
  const t=leanFar(), F=pose.files[f]; if(t===1) return;
  F.quaternions.forEach(r=>{const a=r[0], b=r[1], s=vdot(a,b)+a[3]*b[3]<0?-1:1, m=a.map((v,i)=>v*(1-t)+s*b[i]*t), l=Math.hypot(...m)||1; r[1]=m.map(v=>v/l)});
  F.positions.forEach(r=>{r[1]=r[0].map((v,i)=>v*(1-t)+r[1][i]*t)})}
function bakePose(){ // the changes become what the next ones start from (another key, more keys)
  const F=pose.files[poseSel.file]; if(isRiding()||!F) return; F.start={q:copyKeys(F.quaternions),p:copyKeys(F.positions)}; poseMove={}}
const poseState=()=>JSON.stringify(isRiding()?{move:poseMove}:{move:poseMove,file:poseSel.file,key:poseSel.key,keys:pose.files[poseSel.file].keys,frames:pose.files[poseSel.file].frames,start:pose.files[poseSel.file].start,original:pose.files[poseSel.file].original,op:pose.files[poseSel.file].originalPositions});
const poseNow=()=>[poseSel.file,poseState()];
function keepPose(){poseUndo.push(poseNow()); poseRedo=[]; if(poseUndo.length>40) poseUndo.shift()}
function undoPose(){if(poseUndo.length){poseRedo.push(poseNow()); putPose(poseUndo.pop())}}
function redoPose(){if(poseRedo.length){poseUndo.push(poseNow()); putPose(poseRedo.pop())}}
function putPose([file,text]){const s=JSON.parse(text); poseMove=s.move;
  if(s.file){poseSel={file:s.file,key:s.key}; const F=pose.files[file]; Object.assign(F,{keys:s.keys,frames:s.frames,start:s.start,original:s.original,originalPositions:s.op}); F.quaternions=copyKeys(F.start.q); F.positions=copyKeys(F.start.p)} else if(!isRiding()) poseSel={file:"leen_back",key:0};
  repose()}
function keyOps(f,fn){const F=pose.files[f]; bakePose(); for(const T of [F.quaternions,F.positions,F.original,F.originalPositions]) T.forEach(row=>fn(row)); F.start={q:copyKeys(F.quaternions),p:copyKeys(F.positions)}; F.dirty=true}
function insertKey(f,k){keepPose(); keyOps(f,row=>row.splice(k+1,0,JSON.parse(JSON.stringify(row[k])))); const F=pose.files[f]; F.keys++; F.frames++; poseSel.key=k+1}
function deleteKey(f,k){const F=pose.files[f]; if(F.keys<=2) return; keepPose(); keyOps(f,row=>row.splice(k,1)); F.keys--; F.frames--; poseSel.key=Math.min(k,F.keys-1)}

// ---- playing -------------------------------------------------------------------------------------
function stopPoseAnim(){if(poseAnim){cancelAnimationFrame(poseAnim); poseAnim=0}}
function stopKeyAnim(){if(keyAnim){clearInterval(keyAnim); keyAnim=0}}
const showRider=(P,R)=>{V3.rider={P,R,shift:[0,0,0]}; draw3d()};
function drawFigures(){if(!pose||!V3.cv||V3.cv.dataset.rider!=="1"||!V3.cv.isConnected||!V3.model) return; const P=poseJoints(poseSel.file,poseSel.key); V3.turned=poseSel.file===MOVE_FILE?moveTurn():null; showRider(P,lastRot)}
function leanAt(t){ // -1 back to 1 forward, as the game blends: from the seat to the lean
  const f=t<0?"leen_back":"leen_forward", F=pose.files[f], a=Math.abs(t), Q=F.quaternions.map(r=>{const p=r[0], q=r[1], s=vdot(p,q)+p[3]*q[3]<0?-1:1, m=p.map((v,i)=>v*(1-a)+s*q[i]*a), l=Math.hypot(...m)||1; return m.map(v=>v/l)});
  const P=poseJoints(f,0,Q,F.positions[0][0].map((v,i)=>v*(1-a)+F.positions[0][1][i]*a)); showRider(P,lastRot)}
function startPoseAnim(){const t0=performance.now(), step=now=>{if(!V3.cv||!V3.cv.isConnected||V3.cv.dataset.rider!=="1"){poseAnim=0; return} leanAt(Math.sin((now-t0)/1000*1.9)); poseAnim=requestAnimationFrame(step)}; poseAnim=requestAnimationFrame(step)}

// ---- the page ------------------------------------------------------------------------------------
// Where a wrist and an ankle are from the grip and the peg on the game's own quads.
const GRIP=[.02,.054,-.147], PEG=[.005,.074,-.027];
function reachPoints(){ // hands to the grips, feet to the pegs, wherever this vehicle has them
  const at=Object.fromEntries(layout.points.map(q=>[q.name,q.position])), was=poseMove, m=copyOf(moveNow()); for(const n in LIMBS) m[n]=[0,0,0];
  poseMove={...was,[moveKey()]:m}; repose(); const P=poseJoints(poseSel.file,poseSel.key), a=vsub(RIDER_ANCHOR,[0,0,0]);
  for(const [n,point,off] of [["handL","lhandlecentre",GRIP],["handR","rhandlecentre",GRIP],["footL","lfootpegcentre",PEG],["footR","rfootpegcentre",PEG]]){const q=at[point], L=LIMBS[n]; if(!q) continue;
    const to=vadd(vsub(q,a),[-L.side*off[0],off[1],off[2]]); m[n]=vsub(to,P[L.bones[2]]).map(v=>+v.toFixed(4))}
  repose()}
function seatPose(key){const s=SEATS[key].set, m=noPose(); if(s.hips) m.hips=[...s.hips]; m.back=s.back||0; m.head=s.head||0; m.elbowL=m.elbowR=s.elbows||0; m.kneeL=m.kneeR=s.knees||0;
  if(s.feet){m.footL=[-s.feet[0],s.feet[1],s.feet[2]]; m.footR=[s.feet[0],s.feet[1],s.feet[2]]} return m}
async function poseNewVehicle(name,key){ // the ready-made way to sit of a ready-made vehicle, saved
  try{await loadPose(name); poseSel={file:"leen_back",key:0}; poseStep="sit"; poseMove={sit:seatPose(key),far:SEATS[key].far}; repose(); await sendPose()} finally{poseScope=null; pose=null}}
async function sendPose(){const files={}; for(const f in pose.files) if(f[0]!=="@"&&pose.files[f].dirty) files[f]={quaternions:pose.files[f].quaternions,positions:pose.files[f].positions}; await api("/api/pose",{files,vehicle:poseScope})}
async function savePose(){
  try{say("Saving..."); await sendPose(); animList=null; const keep={...poseSel}; await loadPose(); if(!RIDING.includes(keep.file)){await loadAnim(keep.file); poseSel={file:keep.file,key:Math.min(keep.key,pose.files[keep.file].keys-1)}} else poseSel=keep;
    drawNav(); draw(); say("Pose saved for "+(poseScope||"every vehicle")+". In the game, quit to the menu and start a race.")}
  catch(e){say("Not saved: "+e.message)}}
const cm=v=>(v>0?"+":"")+Math.round(v*100)+" cm", deg=v=>(v>0?"+":"")+Math.round(v)+"\u00b0";
// The rider on the vehicle in 3D, with dots to drag. hooks: busy() while it plays, keep() before a change, changed(), done().
function poseStage(left,hooks){
  const cv=el("canvas"); cv.width=1000; cv.height=750; cv.dataset.rider="1"; left.append(cv); const ov=overlay(cv); left.append(viewButtons(V3,()=>draw3d()));
  Object.assign(V3,{cv,ov:null,gl:null,meshes:null,tex:{},rider:null,hover:-1,back:[.2,.225,.26],dist:Math.min(V3.dist,3.2),after:null,cageOver:null}); poseHover="";
  const dots=()=>{const R=V3.rider; return R&&R.W?HANDLES.map(([key,b,label])=>({key,label,b,w:R.W(R.P[b])})).map(d=>({...d,at:projectW(d.w)})).filter(d=>d.at):[]};
  V3.after=()=>{const g=ov.getContext("2d"); g.clearRect(0,0,ov.width,ov.height); if(hooks.busy()) return; for(const d of dots()){const on=d.key===poseGrab||d.key===poseHover; dot(g,d.at,WAYS[wayOf(d.key)].colour,on?10:d.key===poseDot?8.5:6.5,on?d.label+": "+WAYS[wayOf(d.key)].label.toLowerCase():""); if(d.key===poseDot||on){g.beginPath(); g.arc(d.at[0],d.at[1],on?14:12,0,7); g.strokeStyle="#fff"; g.lineWidth=2; g.stroke()}}};
  const key=el("div","dotkey"); left.append(key);
  const next=(k,to)=>{const n=DOT_WAYS[dotKind(k)].length; poseWay[k]=to===undefined?((poseWay[k]||0)+1)%n:to; if(poseBoth&&/[LR]$/.test(k)) poseWay[k.slice(0,-1)+(k.endsWith("L")?"R":"L")]=poseWay[k]; paintKey(); draw3d()};
  function paintKey(){ // under the picture: the dot chosen, what a drag does to it, and what else it can do
    key.textContent=""; const row=el("div","row"), [,,label]=HANDLES.find(h=>h[0]===poseDot); row.append(el("b","",label));
    DOT_WAYS[dotKind(poseDot)].forEach((w,i)=>{const b=el("button",w===wayOf(poseDot)?"on":""), c=el("i"); c.style.background=WAYS[w].colour; b.append(c,WAYS[w].label); b.title=DOT_NOTE[dotKind(poseDot)+" "+w]; b.setAttribute("aria-pressed",w===wayOf(poseDot)); b.onclick=()=>next(poseDot,i); row.append(b)});
    const l=el("label","both"), c=el("input"); c.type="checkbox"; c.id="bothsides"; c.checked=poseBoth; c.onchange=()=>{hooks.both(c.checked); paintKey()}; l.append(c,"Left and right together"); row.append(l);
    key.append(row,el("p","note",DOT_NOTE[dotKind(poseDot)+" "+wayOf(poseDot)]+" Click a dot to change what a drag does; the color shows which it is."))}
  cv.oncontextmenu=e=>{e.preventDefault()};
  const hit=e=>{const m=onCanvas(cv,e); let best=null, near=17*17; for(const d of dots()){const far=(d.at[0]-m[0])**2+(d.at[1]-m[1])**2; if(far<near){near=far; best=d}} return best};
  let turn=null, held=null;
  cv.onpointerdown=e=>{cv.setPointerCapture(e.pointerId); const d=hooks.busy()?null:hit(e); if(!d){turn=[e.clientX,e.clientY]; return} poseGrab=d.key; const first=poseDot!==d.key; poseDot=d.key; if(/[LR]$/.test(d.key)) poseSide=d.key.slice(-1); paintKey();
    held={d,first,from:[e.clientX,e.clientY],was:copyOf(moveNow()),P:V3.rider.P.map(p=>[...p]),R:V3.rider.R.map(q=>[...q]),to:null,going:false}; draw3d()};
  cv.onpointerup=cv.onpointercancel=()=>{const h=held; turn=held=null; poseGrab=""; if(h&&!h.going) next(h.d.key); draw3d(); if(h&&h.going) hooks.done()};
  cv.onpointermove=e=>{
    if(turn){V3.yaw-=(e.clientX-turn[0])*.01; V3.pitch=clampTo(V3.pitch+(e.clientY-turn[1])*.01,-1.2,1.45); turn=[e.clientX,e.clientY]; draw3d(); return}
    if(!held){const d=hooks.busy()?null:hit(e), k=d?d.key:""; if(k!==poseHover){poseHover=k; draw3d()} cv.style.cursor=k?"grab":""; return}
    if(!held.going){if(Math.hypot(e.clientX-held.from[0],e.clientY-held.from[1])<4) return; held.going=true; hooks.keep(); poseMove[moveKey()]=copyOf(held.was); repose(); held.to=copyOf(poseReach)}
    const s=dragged(V3,e,held.from,held.d.w), d=[-s[0],s[1],s[2]], m=copyOf(held.was), key=held.d.key, other=key.slice(0,-1)+(key.endsWith("L")?"R":"L"), lim=(v,a)=>+clampTo(v,-a,a).toFixed(4), way=wayOf(key);
    // a drag as a turn, as if a ball were turned under the mouse
    const f=V3.cam.f, spin=vcross([f[0],-f[1],-f[2]],d), much=vlen(d), ball=k=>much>1e-5?aroundAxis(spin,much*k):[0,0,0,1], around=(axis,k)=>much>1e-5?vdot(spin,axis)*k:0;
    const mirror=q=>[q[0],-q[1],-q[2]], place=(n,K,F)=>{ // hand or foot n to F, and its elbow or knee to K: as the two numbers the sliders have
      const L=LIMBS[n], j=n.replace("hand","elbow").replace("foot","knee"), to=held.to[n]||held.P[L.bones[2]]; m[n]=held.was[n].map((v,i)=>lim(v+F[i]-to[i],1.2)); m[j]=0; if(!m[n].some(v=>v)) m[n][1]=1e-4;
      poseMove[moveKey()]=m; repose(); const P=poseJoints(poseSel.file,poseSel.key), S=P[L.bones[0]], axis=vunit(vsub(P[L.bones[2]],S)), side=v=>vadd(v,axis,-vdot(v,axis)), a=side(vsub(P[L.bones[1]],S)), b=side(vsub(K,S));
      if(vlen(a)>.005&&vlen(b)>.005) m[j]=lim(Math.atan2(vdot(vcross(a,b),axis),vdot(a,b))*180/Math.PI*L.side,180); const o=n.slice(0,-1)+(n.endsWith("L")?"R":"L"); if(poseBoth){m[o]=[-m[n][0],m[n][1],m[n][2]]; m[j.slice(0,-1)+o.slice(-1)]=m[j]}};
    const turnEnd=n=>{ // the hand or foot itself, at the wrist or ankle
      const b=LIMBS[n].bones[2], up=held.R[pose.parents[b]], q=qmulP(qmulP(qmulP(qconj(up),ball(220)),up),eulerQ(...(held.was.bones[b]||[0,0,0]))), a=angleQ(q); m.bones[b]=a; if(poseBoth) m.bones[LIMBS[other].bones[2]]=mirror(a)};
    if(way==="turn"){
      if(key==="hips") m.hipTurn=angleQ(qmulP(ball(170),eulerQ(...held.was.hipTurn))).map(v=>lim(v,90));
      else if(key==="back") m.twist=lim(m.twist+around([0,1,0],260),80); else if(key==="head"){m.headTurn=lim(m.headTurn+around([0,1,0],420),85); m.head=lim(m.head+around([1,0,0],420),70)}
      else turnEnd(key)}
    else if(way==="along"&&key==="hips"){ // everything: hands and feet as far as the hips
      m.side=lim(m.side+d[0],.7); m.hips=[lim(m.hips[0]+d[1],.7),lim(m.hips[1]+d[2],.7)]; const by=[m.side-held.was.side,m.hips[0]-held.was.hips[0],m.hips[1]-held.was.hips[1]]; if(poseHeld) for(const n in LIMBS) m[n]=m[n].map((v,i)=>lim(v+by[i],1.2))}
    else if(way==="along"||way==="bend"){
      const n=key.replace("elbow","hand").replace("knee","foot"), [u,j,e]=LIMBS[n].bones, S=held.P[u], K=held.P[j], F=held.P[e], a=vlen(vsub(K,S));
      if(way==="along"){const to=vadd(S,vunit(vsub(vadd(K,d),S)),a); place(n,to,vadd(F,vsub(to,K)))}
      else{ // about the joint, in the limb's own plane; straight limbs bend the way they are made to
        let out=vsub(K,vadd(S,vsub(F,S),vdot(vsub(K,S),vsub(F,S))/(vdot(vsub(F,S),vsub(F,S))||1))); if(vlen(out)<.01) out=n.startsWith("hand")?[LIMBS[n].side*.4,-.6,-.7]:[0,.2,1]; out=vunit(out);
        const thigh=vsub(K,S), shin=vsub(F,K), axis=vunit(vcross(thigh,out)), now=Math.acos(clampTo(vdot(vunit(thigh),vunit(shin)),-1,1))*180/Math.PI, want=clampTo(now+vdot(d,out)*330,2,150); place(n,K,vadd(K,qrot(aroundAxis(axis,now-want),shin)))}}
    else if(key==="hips"){m.side=lim(m.side+d[0],.7); m.hips=[lim(m.hips[0]+d[1],.7),lim(m.hips[1]+d[2],.7)]}
    else if(key==="back"){m.back=lim(m.back+d[2]*150,80); m.lean=lim((m.lean||0)+d[0]*150,60)} else if(key==="head"){m.head=lim(m.head+d[2]*260,70); m.headTilt=lim(m.headTilt+d[0]*260,50)}
    else if(LIMBS[key]){m[key]=m[key].map((v,i)=>lim(v+d[i],1)); if(poseBoth) m[other]=[-m[key][0],m[key][1],m[key][2]]}
    else{const L=LIMBS[key.replace("elbow","hand").replace("knee","foot")], S=held.P[L.bones[0]], axis=vunit(vsub(held.P[L.bones[2]],S)), flat=v=>vadd(v,axis,-vdot(v,axis)), a=flat(vsub(held.P[L.bones[1]],S)), b=flat(vadd(vsub(held.P[L.bones[1]],S),d));
      const deg=Math.atan2(vdot(vcross(a,b),axis),vdot(a,b))*180/Math.PI; m[key]=lim(m[key]+deg*L.side,120); if(poseBoth) m[other]=m[key]}
    poseMove[moveKey()]=m; hooks.changed()};
  cv.onwheel=e=>{e.preventDefault(); V3.dist=clampTo(V3.dist*(e.deltaY>0?1.1:.9),.8,10); draw3d()};
  paintKey(); return cv}
let poseTurns=false;
function pairUp(on){poseBoth=on; posePair[poseSel.file===MOVE_FILE?"move":"pose"]=on; const c=$("#bothsides"); if(c) c.checked=on}
function bodyPanels(right,slide,panels,changed){ // the sliders of one pose: body, arms and legs, single bones; the first box is given back
    const m=moveNow();
    const body=el("div","panel"); body.append(el("h4","","Body")); right.append(body);
    slide(body,"Hips up",()=>m.hips[0],v=>m.hips[0]=v,-.4,.6,.005,cm); slide(body,"Hips forward",()=>m.hips[1],v=>m.hips[1]=v,-.5,.5,.005,cm); slide(body,"Hips to the right",()=>m.side||0,v=>m.side=v,-.5,.5,.005,cm); slide(body,"Back forward",()=>m.back,v=>m.back=v,-60,60,1,deg); slide(body,"Lean to the right",()=>m.lean||0,v=>m.lean=v,-50,50,1,deg); slide(body,"Head down",()=>m.head,v=>m.head=v,-70,70,1,deg);
    const turns=el("details","panel"); turns.append(el("summary","","Turn the hips, back and head")); turns.open=poseTurns; turns.ontoggle=()=>{poseTurns=turns.open}; right.append(turns);
    slide(turns,"Back to the right",()=>m.twist,v=>m.twist=v,-80,80,1,deg); slide(turns,"Look to the right",()=>m.headTurn,v=>m.headTurn=v,-85,85,1,deg); slide(turns,"Head tilt right",()=>m.headTilt,v=>m.headTilt=v,-50,50,1,deg);
    ["Hips tip forward","Hips to the right","Hips tip left"].forEach((label,i)=>slide(turns,label,()=>m.hipTurn[i],v=>m.hipTurn[i]=v,-90,90,1,deg));
    const hold=el("label","row"), hb=el("input"); hb.type="checkbox"; hb.checked=poseHeld; hb.onchange=()=>{poseHeld=hb.checked; changed()}; hold.append(hb,"Hands and feet stay where they are"); body.append(hold);
    const limbs=el("div","panel"); limbs.append(el("h4","","Arms and legs")); right.append(limbs);
    const both=el("label","row"), bb=el("input"); bb.type="checkbox"; bb.checked=poseBoth; bb.onchange=()=>{pairUp(bb.checked); panels()}; both.append(bb,"Same on left and right"); limbs.append(both);
    if(!poseBoth){const r=el("div","row"); for(const [k,t] of [["L","Left"],["R","Right"]]){const b=el("button",poseSide===k?"on":"",t); b.onclick=()=>{poseSide=k; panels()}; r.append(b)} limbs.append(r)}
    const s=poseBoth?"R":poseSide, o=s==="R"?"L":"R", sign=s==="R"?1:-1, pair=(n,i,v)=>{m[n+s][i]=i===0?v*sign:v; if(poseBoth) m[n+o][i]=i===0?-v*sign:v}, one=(n,v)=>{m[n+s]=v; if(poseBoth) m[n+o]=v};
    for(const [n,label,joint,jlabel] of [["hand","Hands","elbow","Elbows"],["foot","Feet","knee","Knees"]]){
      slide(limbs,label+" up",()=>m[n+s][1],v=>pair(n,1,v),-.5,.9,.005,cm); slide(limbs,label+" forward",()=>m[n+s][2],v=>pair(n,2,v),-.6,.7,.005,cm); slide(limbs,label+" apart",()=>m[n+s][0]*sign,v=>pair(n,0,v),-.35,.6,.005,cm); slide(limbs,jlabel+" turn",()=>m[joint+s],v=>one(joint,v),-110,110,1,deg)}
    const more=el("details","panel"); more.append(el("summary","","One bone at a time")); more.open=poseMore; more.ontoggle=()=>{poseMore=more.open}; right.append(more);
    const bl=el("label","slide"), bs=el("select"); bs.style.gridColumn="2 / 4"; for(const b in BONE_NAME) bs.append(new Option((m.bones[b]?"\u25cf ":"")+BONE_NAME[b],b)); bs.value=poseBone; bs.onchange=()=>{poseBone=+bs.value; panels()}; bl.append(el("span","","Bone"),bs); more.append(bl);
    ["Tilt","Twist","Sideways"].forEach((label,i)=>slide(more,label,()=>(m.bones[poseBone]||[0,0,0])[i],v=>{const q=m.bones[poseBone]||[0,0,0]; q[i]=v; if(q.some(x=>x)) m.bones[poseBone]=q; else delete m.bones[poseBone]},-180,180,1,deg));
    return body}
function drawPose(main){
  if(poseSel.file===MOVE_FILE){poseSel={file:"leen_back",key:0}; poseMove={}; poseUndo=[]; poseRedo=[]} V3.turned=null;
  if(!pose||!layout){Promise.all([pose?0:loadPose(),layout?0:loadLayout()]).then(draw).catch(e=>say(e.message)); return}
  main.append(el("h2","","Rider pose"),el("p","note","How the rider sits on "+current+". Drag a dot, or use the sliders. The hands and feet stay where they are while the body moves."));
  const page=el("div","tirepage"), left=el("div","tireview"), right=el("div","tireset"); page.append(left,right); main.append(page);
  const hooks={busy:()=>poseAnim||keyAnim,keep:keepPose,changed:()=>changed(),done:()=>{panels(); drawNav()},both:on=>{pairUp(on); panels()}}; poseBoth=posePair.pose; const cv=poseStage(left,hooks); let line=null;
  const lineHere=el("div"); left.append(lineHere,el("div","note","Drag a dot to move it, drag anywhere else to turn, scroll to zoom."));
  function changed(){repose(); drawFigures(); const save=$("#savepose"); if(save) save.disabled=!poseUnsaved(); Undo.paint(); const s=$("#posestate"); if(s) s.textContent=stateText(); say(poseUnsaved()?"Not saved yet":"")}
  const stateText=()=>{const own=Object.values(pose.files).some(f=>f.changed), who=poseScope||"every vehicle"; return poseUnsaved()?"Changed, not saved yet.":own?"Saved: "+who+" has its own pose.":"As the game has it."};
  const slide=(p,label,get,set,lo,hi,step,show)=>{const l=el("label","slide"), r=el("input"), o=el("output"); r.type="range"; r.min=lo; r.max=hi; r.step=step; r.value=get(); let going=false; const paint=()=>o.textContent=show(get());
    r.oninput=()=>{if(!going){going=true; stopAll(); keepPose()} set(parseFloat(r.value)); paint(); changed()}; r.onchange=()=>{going=false; drawNav()}; paint(); l.append(el("span","",label),r,o); p.append(l)};
  const stopAll=()=>{stopPoseAnim(); stopKeyAnim()};
  function timeline(){lineHere.textContent=""; line=null; if(!isRiding()) lineHere.append(makeTimeline(()=>panels()))}
  function go(step){stopAll(); poseStep=step; [poseSel.file,poseSel.key]=STEPS[step].at; panels(); drawFigures()}
  function panels(){
    const top=$("#main").scrollTop; right.textContent=""; const m=moveNow();
    const what=el("div","panel"); right.append(what); what.append(el("h4","","What to change"));
    const kind=el("div","row"); what.append(kind); const ride=el("button",isRiding()?"on":"","Riding"), trick=el("button",isRiding()?"":"on","Tricks and the rest"); kind.append(ride,trick);
    ride.onclick=()=>{if(isRiding()) return; if(poseUnsaved()){say("Save or undo these changes first."); return} poseMove={}; poseUndo=[]; poseRedo=[]; go("sit"); timeline()};
    trick.onclick=async()=>{if(!isRiding()) return; if(poseUnsaved()){say("Save or undo these changes first."); return} try{animList=animList||await api("/api/anims?vehicle="+encodeURIComponent(poseScope||"")); const first=animList.find(a=>a.name.startsWith("Stunts/"))||animList[0]; await pickAnim(first.name)}catch(e){say(e.message)}};
    if(isRiding()){const steps=el("div","row"); what.append(steps); for(const [k,s] of Object.entries(STEPS)){const b=el("button",k===poseStep&&!poseAnim?"on":"",s.label); b.setAttribute("aria-pressed",k===poseStep); b.onclick=()=>go(k); steps.append(b)}
      const play=el("button",poseAnim?"on":"",poseAnim?"\u25a0 Stop":"\u25b6 Play"); play.title="The rider leaning back and forward, blended as the game does"; play.onclick=()=>{if(poseAnim){stopPoseAnim(); drawFigures()} else startPoseAnim(); panels()}; steps.append(play);
      what.append(el("p","note",poseStep==="sit"?"The game mixes sitting with the two leans. A change to Sitting goes to all three.":"This changes only the full "+(poseStep==="back"?"backward":"forward")+" lean, on top of Sitting."))}
    else{const row=el("div","row"); row.append(makePicker(pickAnim)); what.append(row); const every=el("label","row"), b=el("input"); b.type="checkbox"; b.checked=poseEvery; b.onchange=()=>{bakePose(); poseEvery=b.checked; panels()}; every.append(b,"Change every key at once"); what.append(every)}
    const who=el("label","slide"), sel=el("select"); sel.style.gridColumn="2 / 4"; sel.append(new Option("Only "+current,current),new Option("Every vehicle","")); sel.value=poseScope; who.append(el("span","","For"),sel); what.append(who);
    sel.onchange=async()=>{if(poseUnsaved()){say("Save or undo these changes first."); sel.value=poseScope; return} stopAll(); const keep={...poseSel}; poseScope=sel.value; animList=null; try{await loadPose(); if(!RIDING.includes(keep.file)){await loadAnim(keep.file); animList=await api("/api/anims?vehicle="+encodeURIComponent(poseScope))} poseSel=keep; draw()}catch(e){say(e.message)}};
    const state=el("p","note",stateText()); state.id="posestate"; what.append(state);
    if(isRiding()&&poseStep==="sit"){const quick=el("div","panel"), row=el("div","row"); quick.append(el("h4","","Ready-made"),row); right.append(quick);
      const game=el("button","","The game's"); game.onclick=()=>{stopAll(); keepPose(); gamePose(); panels(); changed()}; row.append(game);
      for(const [k,s] of Object.entries(SEATS)){const b=el("button","",s.label); b.title=s.about; b.onclick=()=>{stopAll(); keepPose(); gamePose(); poseMove.sit=seatPose(k); poseMove.far=s.far; panels(); changed()}; row.append(b)}
      const grip=el("button","","Hands on the bars, feet on the pegs"); grip.title="Where this vehicle has them now: use it after moving the handlebars on the Layout page"; grip.onclick=()=>{stopAll(); keepPose(); reachPoints(); panels(); changed()}; const r2=el("div","row"); r2.append(grip); quick.append(r2)}
    const body=bodyPanels(right,slide,panels,changed);
    if(isRiding()) slide(body,"How far they lean",leanFar,v=>poseMove.far=v,0,1.3,.05,v=>Math.round(v*100)+"%");
    const acts=el("div","row"), save=el("button","primary","Save pose"), undo=Undo.button(), game=el("button","",isRiding()?"Back to the game's pose":"Back to the game's"); save.id="savepose"; save.disabled=!poseUnsaved();
    save.onclick=savePose;
    game.onclick=async()=>{stopAll(); if(isRiding()){keepPose(); gamePose(); panels(); changed(); return} if(!confirm("Put this animation back to "+(poseScope?"what every vehicle has":"the game's")+"?")) return;
      try{const f=poseSel.file; await api("/api/pose",{reset:true,vehicle:poseScope,file:f}); await loadPose(); animList=await api("/api/anims?vehicle="+encodeURIComponent(poseScope||"")); await loadAnim(f); poseSel={file:f,key:0}; drawNav(); draw(); say("It is back.")}catch(e){say(e.message)}};
    acts.append(save,undo,game); right.append(acts); $("#main").scrollTop=top}
  async function pickAnim(name){if(poseUnsaved()){say("Save or undo these changes first."); return} stopAll(); await loadAnim(name); poseMove={}; poseUndo=[]; poseRedo=[]; poseSel={file:name,key:0}; timeline(); panels(); drawFigures()}
  timeline(); panels(); Undo.page(()=>{panels(); timeline(); changed()}); load3d().then(async()=>{await loadRiderModel(); drawFigures()}).catch(e=>say(e.message))}
function gamePose(){ // the riding pose from the game's own again; saving it takes the changed files away
  for(const f of RIDING){const F=pose.files[f]; F.start={q:copyKeys(F.original),p:copyKeys(F.originalPositions)}; F.reset=F.changed} poseMove={}; repose()}
