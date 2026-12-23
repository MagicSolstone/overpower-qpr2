"use strict";
// The vehicle Studio's bigger pages: choosing and making a vehicle, the shape cage and own models of the parts page, and
// moving what the vehicle is put together from. Shares its helpers with vehicle_editor.html, which loads it first.

const CORNER=-.75;                                      // the camera's turn that shows a vehicle's front and side
const clampTo=(v,lo,hi)=>Math.max(lo,Math.min(hi,v));
const VIEW_BUTTONS=[["Corner",CORNER,.3],["Left side",Math.PI/2,0],["Right side",-Math.PI/2,0],["Front",0,0],["Back",Math.PI,0],["Top",0,1.4]];
function viewButtons(V,redraw){
  const row=el("div","row");
  for(const [label,yaw,pitch] of VIEW_BUTTONS){const b=el("button","",label); b.onclick=()=>{V.yaw=yaw; V.pitch=pitch; redraw()}; row.append(b)}
  return row}
function turnable(cv,V,redraw,near=.8,far=10){ // drag to turn, scroll to zoom
  let from=null;
  cv.onpointerdown=e=>{cv.setPointerCapture(e.pointerId); from=[e.clientX,e.clientY]}; cv.onpointerup=cv.onpointercancel=()=>from=null;
  cv.onpointermove=e=>{if(!from) return; V.yaw-=(e.clientX-from[0])*.01; V.pitch=clampTo(V.pitch+(e.clientY-from[1])*.01,-1.2,1.45); from=[e.clientX,e.clientY]; redraw()};
  cv.onwheel=e=>{e.preventDefault(); V.dist=clampTo(V.dist*(e.deltaY>0?1.1:.9),near,far); redraw()}}
function overlay(cv){ // a second canvas over the 3D one, for dots and lines
  const hold=el("div","hold"), ov=el("canvas","over"); ov.width=cv.width; ov.height=cv.height; cv.replaceWith(hold); hold.append(cv,ov); return ov}
const onCanvas=(cv,e)=>{const r=cv.getBoundingClientRect(); return [(e.clientX-r.left)*cv.width/r.width,(e.clientY-r.top)*cv.height/r.height]};
function dot(g,q,colour,size,label){
  g.beginPath(); g.arc(q[0],q[1],size,0,7); g.fillStyle=colour; g.fill(); g.lineWidth=2; g.strokeStyle="#0b0f13"; g.stroke();
  if(!label) return; g.font="600 17px 'Segoe UI',sans-serif"; const w=g.measureText(label).width+14, x=clampTo(q[0]+14,4,g.canvas.width-w-4), y=clampTo(q[1]-28,4,g.canvas.height-30);
  g.fillStyle="rgba(10,12,14,.85)"; g.fillRect(x,y,w,26); g.fillStyle="#fff"; g.fillText(label,x+7,y+19)}
// How far a drag of the mouse is in metres, along the screen, at the depth of a point.
function dragged(V,e,from,at){
  const c=V.cam, r=V.cv.getBoundingClientRect(), far=[0,1,2].reduce((s,k)=>s+(at[k]-c.eye[k])*c.f[k],0);
  const a=(e.clientX-from[0])/r.width*2*c.tn*c.asp*far, b=-(e.clientY-from[1])/r.height*2*c.tn*far;
  return [0,1,2].map(k=>c.s[k]*a+c.u[k]*b)}

// ---- choosing a vehicle: every one as a picture ------------------------------------------------
const pictures=new Map();               // the last picture of each, shown while a fresh one is drawn
async function showGallery(){
  await fillCars(current||undefined);
  document.body.classList.add("plain");
  const main=$("#main"); main.textContent=""; say(""); main.scrollTop=0;
  const top=el("div","galleryhead"), make=el("button","primary big","+ New vehicle"); make.id="newvehicle"; make.onclick=()=>showNew().catch(e=>say(e.message));
  top.append(el("h2","","Vehicles"),make); main.append(top,el("p","note","Choose one to change it, or make a new one of your own."));
  const tile=(grid,car)=>{const b=el("button","car"), img=el("img"), s=el("small","",car.base?"Yours, from "+car.base:"From the game"); img.alt=car.name; if(pictures.has(car.name)) img.src=pictures.get(car.name);
    if(car.changed) s.append(el("i",""," \u25cf changed"));
    b.append(img,el("b","",car.name),s); b.onclick=()=>openCar(car.name).catch(e=>say(e.message)); grid.append(b);
    Promise.all([api("/api/model/"+encodeURIComponent(car.name)),api("/api/layout/"+encodeURIComponent(car.name))])
      .then(([model,l])=>still(car.name,model,l.points,{width:840,height:540,dist:2.7}))
      .then(url=>{pictures.set(car.name,url); img.src=url}).catch(()=>{img.alt="no picture"})};
  const own=vehicles.filter(v=>v.base), games=vehicles.filter(v=>!v.base);
  if(own.length){main.append(el("h3","part","Yours")); const g=el("div","cars"); main.append(g); own.forEach(c=>tile(g,c)); main.append(el("h3","part","From the game"))}
  const g=el("div","cars"); main.append(g); games.forEach(c=>tile(g,c))}
async function openCar(name,page){
  document.body.classList.remove("plain"); $("#find").value=""; $("#car").value=name; V3.model=null; pose=null; bolts=null; tires=null; layout=null; card=null; paint=null; boltsDirty=false; group=page===undefined?PARTS_GROUP:page;
  Object.assign(V3,{yaw:CORNER,pitch:.3,dist:3}); riderWant=null; layoutUndo=[]; boltsDirty=tireDirty=layoutDirty=dirty=false;
  await load(name); showCopyButtons()}

// ---- a new vehicle: a quad to start from, a ready-made look, a name ----------------------------
const NV={cv:null,gl:null,tex:{},still:false,back:[.2,.225,.26],yaw:CORNER,pitch:.25,dist:3.2,redraw(){if(NV.model) renderVehicle(NV,NV.points)}};
const bases=new Map();                                  // vehicle: what its pictures are drawn from
const baseOf=async name=>{
  if(!bases.has(name)) bases.set(name,Promise.all([api("/api/model/"+encodeURIComponent(name)),api("/api/layout/"+encodeURIComponent(name)),api("/api/kits/"+encodeURIComponent(name)),api("/api/parts/"+encodeURIComponent(name)),api("/api/game-wheels")])
    .then(([model,layout,kits,parts,wheels])=>({model,points:layout.points,kits,parts,wheels})));
  return bases.get(name)};
async function kitModel(name,key,colours){ // the vehicle with a kit on, as the drawing takes it
  const b=await baseOf(name), kit=b.kits.kits[key]; if(key==="same") return {model:{...b.model},points:b.points,texData:null,spec:null};
  const out={model:{...b.model,...(b.model.wheelMeshes&&!kit.tires?{}:b.wheels),parts:[]},points:b.points,texData:{},spec:kit.parts&&copyOf(kit.parts)}, gone=new Set(), hide=kit.parts?kit.parts.hide:[];
  hide.filter(h=>h!=="bodywork").forEach(h=>(b.kits.hide[h]||[]).forEach(f=>gone.add(f)));
  out.model.parts=b.parts.plain.filter(p=>!gone.has(p.part));
  if(kit.tires){const r=await api("/api/tires-preview",kit.tires); out.model.wheelMeshes=r.wheelMeshes; out.model.wheelPatches={}; out.texData.TY_="data:image/png;base64,"+r.picture}
  if(out.spec&&out.spec.parts.length){
    if(colours) paintKit(out.spec,colours);
    const r=await api("/api/parts-preview",{...out.spec,vehicle:name}); out.texData.PT_="data:image/png;base64,"+r.picture;
    out.model.parts=[...out.model.parts,...r.parts.map(d=>({part:"bolt",point:null,meshes:[{tex:"PT_",data:d}]}))]}
  return out}
const kitBody=spec=>spec&&spec.parts.find(p=>p.kind==="body");
function paintKit(spec,colours){const p=kitBody(spec); if(p) Object.assign(p,colours)}
async function showNew(from){
  const main=$("#main"); main.textContent=""; say(""); main.scrollTop=0; document.body.classList.add("plain");
  if(!vehicles.length) await fillCars();
  const set={base:from&&vehicles.some(v=>v.name===from)?from:(vehicles.find(v=>v.name==="Bandit")||vehicles[0]).name,kit:"same",colours:null}; let ask=0;
  const back=el("button","","\u2039 All vehicles"); back.onclick=()=>showGallery().catch(e=>say(e.message));
  const head=el("div","galleryhead"); head.append(back,el("h2","","New vehicle")); main.append(head,el("p","note","Pick how it looks to begin with. Everything can be changed afterwards: the body, the parts, the tires, the colors and how it drives. The vehicle you start from stays as it is."));
  const page=el("div","tirepage"), left=el("div","tireview"), right=el("div","tireset"); right.style.maxWidth="640px"; page.append(left,right); main.append(page);
  const cv=el("canvas"); cv.width=1000; cv.height=750; left.append(cv,viewButtons(NV,NV.redraw)); free3d(NV); Object.assign(NV,{cv,gl:null,model:null,tex:{},yaw:CORNER,pitch:.25,dist:3.2}); turnable(cv,NV,NV.redraw,1.2);
  const first=el("div","panel"); right.append(first);
  const nameRow=el("label","slide"), name=el("input"), hint=el("div","note"); name.maxLength=16; name.placeholder="its name"; name.id="newname"; name.style.gridColumn="2 / 4"; nameRow.append(el("span","","Name"),name);
  const baseRow=el("label","slide"), base=el("select"); base.style.gridColumn="2 / 4"; base.id="newbase"; for(const v of vehicles){const o=el("option","",v.name); base.append(o)} base.value=set.base; baseRow.append(el("span","","Drives like"),base);
  const colours=el("div","swatches"); first.append(nameRow,baseRow,colours,hint);
  const make=el("button","primary big","Make it"); make.id="makevehicle"; make.disabled=true; const row=el("div","row"); row.append(make); first.append(row);
  const looks=el("div","panel"), tiles=el("div","parttiles kits"); looks.append(el("h4","","Looks like"),tiles); right.append(looks);
  const free=()=>{let n=1, plain=s=>s.toLowerCase(); const stem=set.kit==="same"?set.base:tidy(info.kits[set.kit].label); const used=new Set(vehicles.map(v=>plain(v.name))); let s=stem.slice(0,14); while(used.has(plain(s))) s=stem.slice(0,13)+(++n); return s};
  const tidy=t=>t.replace(/[^A-Za-z0-9]+(.)?/g,(_,c)=>c?c.toUpperCase():"");
  let info=null, typed=false;
  function check(){
    const n=name.value.trim(), used=vehicles.some(v=>v.name.toLowerCase()===n.toLowerCase());
    const why=!info?"":info.left<=0?"You have as many vehicles as the game can hold. Delete one of yours first.":!n?"It needs a name.":used?"There is already a vehicle called "+n+".":!/^[A-Za-z][A-Za-z0-9]{0,15}$/.test(n)?"The name can have letters and numbers, no spaces, and starts with a letter.":"";
    hint.textContent=why; hint.hidden=!why; make.disabled=!!why||!info}
  name.oninput=()=>{typed=true; check()};
  function swatches(){
    colours.textContent=""; const p=info&&kitBody(info.kits[set.kit].parts); if(!p) return; set.colours={main:p.main,second:p.second};
    for(const [key,label] of [["main","Color"],["second","Second color"]]){const l=el("label","",label), i=el("input"); i.type="color"; i.value=p[key]; i.oninput=()=>{set.colours[key]=i.value; clearTimeout(swatches.t); swatches.t=setTimeout(show,120)}; l.append(i); colours.append(l)}}
  async function show(){
    const mine=++ask; try{const m=await kitModel(set.base,set.kit,set.colours); if(mine!==ask||NV.cv!==cv) return; free3d(NV); Object.assign(NV,m,{name:set.base}); NV.redraw()}catch(e){if(mine===ask) say(e.message)}}
  function choose(key){set.kit=key; set.colours=null; for(const b of tiles.children) {b.classList.toggle("on",b.dataset.kit===key); b.setAttribute("aria-pressed",b.dataset.kit===key)} if(!typed) name.value=free(); swatches(); check(); show()}
  async function start(){
    const b=set.base; info=(await baseOf(b)).kits; if(b!==set.base) return; tiles.textContent="";
    for(const [key,k] of Object.entries(info.kits)){const t=el("button","tirecard"), img=el("img"); img.alt=""; t.dataset.kit=key; t.title=k.about; t.append(img,el("b","",key==="same"?"Same as "+b:k.label),el("small","",k.about)); t.onclick=()=>choose(key); tiles.append(t);
      kitModel(b,key).then(m=>still(b,m.model,m.points,{width:360,height:270,dist:2.9,texData:m.texData})).then(u=>img.src=u).catch(()=>{img.alt="no picture"})}
    choose(set.kit)}
  base.onchange=()=>{set.base=base.value; start().catch(e=>say(e.message))};
  make.onclick=async()=>{make.disabled=true; say("Making "+name.value.trim()+"...");
    try{const spec=set.kit==="same"?null:copyOf(info.kits[set.kit].parts); if(spec&&set.colours) paintKit(spec,set.colours);
      const r=await api("/api/vehicle-new",{base:set.base,name:name.value.trim(),kit:set.kit,parts:spec}); bases.delete(r.name); if(r.pose) await poseNewVehicle(r.name,r.pose); await fillCars(r.name); await openCar(r.name); say(r.name+" is made. In the game it is after the game's own vehicles on the select screen.")}
    catch(e){say("Not made: "+e.message); check()}};
  await start()}

// ---- the parts page: a cage of dots round a part that bends its shape --------------------------
// 27 points: across, up, forward, three of each; the middle one is inside and is not shown (tools/own_parts.py).
let caging=false, cageBoth=true, cageHover=-1;
const CAGE=[...Array(27).keys()].map(i=>[i%3,Math.floor(i/3)%3,Math.floor(i/9)]);
const cageRest=(box,i)=>[0,1,2].map(k=>box[0][k]+(box[1][k]-box[0][k])*CAGE[i][k]/2);
const cageOf=p=>p.shape?p.shape.map(q=>[...q]):CAGE.map(()=>[0,0,0]);
function setCage(p,cage){const pull=bolts.pull; cage=cage.map(q=>q.map(v=>+clampTo(v,-pull,pull).toFixed(4))); if(cage.some(q=>q.some(v=>Math.abs(v)>1e-4))) p.shape=cage; else delete p.shape}
function partTurn(p){const r=Math.PI/180, ct=Math.cos(p.tilt*r), st=Math.sin(p.tilt*r), cy=Math.cos(p.turn*r), sy=Math.sin(p.turn*r);
  return {out:([x,y,z])=>{const b=y*ct+z*st, c=z*ct-y*st; return [x*cy+c*sy,b,c*cy-x*sy]}, into:([x,y,z])=>{const a=x*cy-z*sy, c=x*sy+z*cy; return [a,y*ct-c*st,y*st+c*ct]}}}
function cageDots(n){ // where each point is in the 3D view, as [its place, its place on the canvas]
  const p=boltSpec.parts[n], box=(V3.boxes||[])[n]; if(!p||!box||!V3.cam) return [];
  const turn=partTurn(p), cage=cageOf(p), move=V3.partMove||[0,0,0];
  return CAGE.map((_,i)=>{const q=turn.out(cageRest(box,i).map((v,k)=>v+cage[i][k])), w=[-(q[0]+p.x+move[0]),q[1]+p.y+move[1],q[2]+p.z+move[2]]; return i===13?null:[w,projectW(w)]})}
function paintCage(){
  const ov=V3.cageOver; if(!ov) return; const g=ov.getContext("2d"); g.clearRect(0,0,ov.width,ov.height);
  for(const s of V3.smoke||[]){const q=projectW([-s[0],s[1],s[2]]); if(!q) continue; g.strokeStyle="rgba(255,255,255,.75)"; g.lineWidth=2; for(const [dx,dy,r] of [[0,0,5],[8,-7,7],[18,-15,9]]){g.beginPath(); g.arc(q[0]+dx,q[1]+dy,r,0,7); g.stroke()}}
  if(!caging||boltPick<0) return; const dots=cageDots(boltPick); if(!dots.length) return;
  g.strokeStyle="rgba(255,190,110,.5)"; g.lineWidth=1.5; g.beginPath();
  CAGE.forEach((c,i)=>{for(let k=0;k<3;k++) if(c[k]<2){const j=i+[1,3,9][k]; if(dots[i]&&dots[j]&&dots[i][1]&&dots[j][1]){g.moveTo(...dots[i][1]); g.lineTo(...dots[j][1])}}}); g.stroke();
  dots.forEach((d,i)=>{if(d&&d[1]) dot(g,d[1],i===cageHover?"#fff":"#f5a04a",i===cageHover?9:CAGE[i].every(v=>v!==1)?7:5.5)})}
function cageHit(e){if(!caging||boltPick<0) return -1; const m=onCanvas(V3.cv,e); let best=-1, near=16*16; cageDots(boltPick).forEach((d,i)=>{if(!d||!d[1]) return; const far=(d[1][0]-m[0])**2+(d[1][1]-m[1])**2; if(far<near){near=far; best=i}}); return best}
const cageTwin=i=>i+2-2*CAGE[i][0];                     // the point across from it
function cageGrab(e,i){const p=boltSpec.parts[boltPick]; return {i,p,from:[e.clientX,e.clientY],at:cageDots(boltPick)[i][0],cage:cageOf(p),going:false}}
function cagePull(h,e){
  const d=dragged(V3,e,h.from,h.at), q=partTurn(h.p).into([-d[0],d[1],d[2]]), cage=h.cage.map(v=>[...v]), twin=cageTwin(h.i);
  if(cageBoth&&twin===h.i) q[0]=0;                      // on the middle line it stays there
  q.forEach((v,k)=>cage[h.i][k]+=v); if(cageBoth&&twin!==h.i){cage[twin][0]-=q[0]; cage[twin][1]+=q[1]; cage[twin][2]+=q[2]}
  setCage(h.p,cage)}
// One press of a shape button: every point moved by a rule. at: where it is now, c: its place in the cage, -1 to 1.
const BENDS=[["Top","narrower","wider",(at,c,s,k)=>[at[0]*(1-k*.12*(c[1]+1)),at[1],at[2]]],
  ["Front","narrower","wider",(at,c,s,k)=>[at[0]*(1-k*.12*(c[2]+1)),at[1],at[2]]],
  ["Front","lower","higher",(at,c,s,k)=>[at[0],at[1]-k*s[1]*.08*(c[2]+1),at[2]]],
  ["Middle","up","down",(at,c,s,k)=>[at[0],at[1]+k*s[1]*.15*(1-c[2]*c[2]),at[2]]],
  ["Middle","fatter","thinner",(at,c,s,k)=>[at[0]*(1+k*.15*(1-c[2]*c[2])),at[1]*(1+k*.15*(1-c[2]*c[2])),at[2]]],
  ["Twist","left","right",(at,c,s,k)=>{const a=k*c[2]*.14; return [at[0]*Math.cos(a)-at[1]*Math.sin(a),at[0]*Math.sin(a)+at[1]*Math.cos(a),at[2]]}],
  ["Lean","back","forward",(at,c,s,k)=>[at[0],at[1],at[2]-k*s[1]*.12*(c[1]+1)]]];
function bendPart(p,box,rule,k){
  const mid=[0,1,2].map(a=>(box[0][a]+box[1][a])/2), size=[0,1,2].map(a=>box[1][a]-box[0][a]), cage=cageOf(p);
  setCage(p,cage.map((q,i)=>{const rest=cageRest(box,i), at=rest.map((v,a)=>v+q[a]-mid[a]), now=rule(at,CAGE[i].map(v=>v-1),size,k); return now.map((v,a)=>v+mid[a]-rest[a])}))}
function shapePanel(box,redo){ // "Shape it" of the chosen part
  const p=boltSpec.parts[boltPick], here=(V3.boxes||[])[boltPick];
  const on=el("label","row"), tick=el("input"); tick.type="checkbox"; tick.checked=caging; tick.id="cageon"; tick.onchange=()=>{caging=tick.checked; redo(); draw3d()}; on.append(tick,"Show the dots, and drag them in the picture"); box.append(on);
  if(caging){const both=el("label","row"), b=el("input"); b.type="checkbox"; b.checked=cageBoth; b.onchange=()=>{cageBoth=b.checked}; both.append(b,"Same on left and right"); box.append(both)}
  const grid=el("div","bends"); box.append(grid);
  for(const [what,one,other,rule] of BENDS){grid.append(el("span","",what)); for(const [label,k] of [[one,1],[other,-1]]){const b=el("button","",label); b.setAttribute("aria-label",what+" "+label); b.onclick=()=>{const size=(V3.boxes||[])[boltPick]||here; if(!size) return; boltKeep(); bendPart(p,size,rule,k); straight.disabled=!p.shape; boltChanged()}; grid.append(b)}}
  const row=el("div","row"), straight=el("button","","Straight again"); straight.disabled=!p.shape; straight.onclick=()=>{boltKeep(); delete p.shape; straight.disabled=true; boltChanged()}; row.append(straight); box.append(row)}

// ---- models of your own as parts, and parts kept for other vehicles ----------------------------
async function rgbaOf(b64,most=1024){ // any picture a browser can open, as its bytes
  const url=URL.createObjectURL(new Blob([Uint8Array.from(atob(b64),c=>c.charCodeAt(0))]));
  try{const img=await loadImage(url), k=Math.min(1,most/Math.max(img.width,img.height)), c=el("canvas"); c.width=Math.max(1,Math.round(img.width*k)); c.height=Math.max(1,Math.round(img.height*k));
    const g=c.getContext("2d"); g.drawImage(img,0,0,c.width,c.height); const d=g.getImageData(0,0,c.width,c.height).data; let s=""; for(let i=0;i<d.length;i+=8192) s+=String.fromCharCode.apply(null,d.subarray(i,i+8192));
    return {width:c.width,height:c.height,rgba:btoa(s)}} finally{URL.revokeObjectURL(url)}}
async function addPartModel(file){
  const send={label:file.name.replace(/\.[^.]*$/,"").replace(/[_-]+/g," ").slice(0,30),file:file.name,data:(await readFileBase64(file))};
  say("Reading "+file.name+"..."); let r=await api("/api/part-model",send);
  if(r.needs) r=await api("/api/part-model",{...send,pictures:await Promise.all(r.needs.map(n=>rgbaOf(n)))});
  bolts.models=r.models; bolts.mine=r.mine; return r}
function ownPart(m){ // a model of yours as a part: its own size, unless that cannot be right for a vehicle
  const big=Math.max(...m.size), k=big>2.4||big<.08?.6/big:1, S=bolts.sizes.own, size=m.size.map((v,i)=>+clampTo(v*k,S[i][0],S[i][1]).toFixed(3));
  return {...copyOf(bolts.presets.shape.part),kind:"own",style:"model",model:m.key,tint:false,main:"#c9ccd1",w:size[0],h:size[1],l:size[2],x:0,y:1,z:0}}
function ownTiles(box,add,redo){
  const drop=(label,go)=>{const b=el("button","reset","\u00d7"); b.title="Remove "+label; b.setAttribute("aria-label",b.title); b.onclick=async e=>{e.stopPropagation(); if(!confirm("Remove "+label+" from the Studio? This cannot be undone.")) return; try{const r=await go(); bolts.models=r.models; bolts.mine=r.mine; redo()}catch(err){say(err.message)}}; return b};
  const tile=(tiles,part,label,remove)=>{const hold=el("div","tilehold"), b=el("button","tirecard"), img=el("img"); img.alt=""; b.append(img,el("b","",label)); b.onclick=()=>add(part); hold.append(b,remove); tiles.append(hold); partStill(part).then(u=>img.src=u).catch(()=>{})};
  const row=el("div","row"), pick=el("input"), go=el("button","","Import a model..."); pick.type="file"; pick.accept=".obj,.glb,.gltf"; pick.hidden=true; go.onclick=()=>pick.click(); go.title="A model from Blender or a website, as .obj, .glb or .gltf"; pick.id="ownmodel";
  pick.onchange=async()=>{const f=pick.files[0]; if(!f) return; try{const r=await addPartModel(f); add(ownPart(r)); say(r.label+" is added"+(r.notes&&r.notes.length?": "+r.notes.join("; "):"")+". Not saved yet")}catch(e){say("Not imported: "+e.message)}};
  row.append(go,pick,el("span","note",".obj, .glb or .gltf")); box.append(row);
  if(bolts.models.length||Object.keys(bolts.mine).length){box.append(el("div","lab","Yours")); const tiles=el("div","parttiles"); box.append(tiles);
    for(const m of bolts.models) tile(tiles,ownPart(m),m.label,drop(m.label,()=>api("/api/part-model",{remove:m.key})));
    for(const [name,p] of Object.entries(bolts.mine)) tile(tiles,p,name,drop(name,()=>api("/api/my-part",{name})))}}
const stills=new Map();
function partStill(part){ // a picture of one part by itself
  const p={...part,x:0,y:0,z:0,pair:false}, key=JSON.stringify(p); if(stills.has(key)) return stills.get(key);
  const big=Math.max(p.w,p.h,p.l*.8,p.kind==="exhaust"?.4:0), made=api("/api/parts-preview",{parts:[p],hide:[]}).then(r=>still(current,{parts:[{part:"bolt",point:null,meshes:[{tex:"PT_",data:r.parts[0]}]}],wheels:[0,1,2,3].map(()=>({offset:[0,0,0],radius:.2,width:.2})),wheelPatches:{},wheelMeshes:{}},[],
    {width:200,height:160,dist:Math.max(.35,big*1.9),yaw:CORNER,pitch:.35,only:"none",texData:{PT_:"data:image/png;base64,"+r.picture}}));
  stills.set(key,made); made.catch(()=>stills.delete(key)); return made}
async function keepPart(p){
  const name=prompt("Keep this part to use on any vehicle. Its name:",partLabel(p)); if(!name) return false;
  if(bolts.mine[name.trim()]&&!confirm("Replace the kept part "+name.trim()+"?")) return false;
  const r=await api("/api/my-part",{name,part:p}); bolts.mine=r.mine; bolts.models=r.models; say(name.trim()+" is kept: it is under Yours in Add a part."); return true}

// ---- layout: what the vehicle is put together from, moved as whole things ----------------------
// Each thing is one or more of the game's named points; a pair stays the same left and right. The game's own names are
// under "Every point", for who wants them.
const THINGS=[
  {key:"fw",label:"Front wheels",pair:[["flwheelcentre"],["frwheelcentre"]]},
  {key:"rw",label:"Rear wheels",one:["rwheelcentre"]},
  {key:"bars",label:"Handlebars",hide:"handlebars",one:["handlebarscentre","lhandlecentre","rhandlecentre"]},
  {key:"lights",label:"Headlights",pair:[["fllightcentre"],["frlightcentre"]]},
  {key:"tail",label:"Tail light",one:["rlightcentre"]},
  {key:"pipe",label:"Exhaust",hide:"exhaust",one:["exhaustcentre","exhaustpivot","exhaustonsmokecentre","exhaustoffsmokecentre"]},
  {key:"smoke",label:"Exhaust smoke",one:["exhaustonsmokecentre","exhaustoffsmokecentre"]},
  {key:"ff",label:"Front fenders",hide:"frontFenders",pair:[["flmudguardcentre","flmudguardpivot"],["frmudguardcentre","frmudguardpivot"]]},
  {key:"rf",label:"Rear fenders",hide:"rearFenders",pair:[["rlmudguardcentre","rlmudguardpivot"],["rrmudguardcentre","rrmudguardpivot"]]},
  {key:"fs",label:"Front suspension",pair:[["flsuspcentre"],["frsuspcentre"]]},
  {key:"rs",label:"Swing arm",one:["rsuspcentre"]},
  {key:"shock",label:"Rear shock",one:["rshockpivot"]}];
let thing="fw", thingHover="", layoutUndo=[], riderWant=null, layoutRider=false, layoutMore="";
const pointsOf=t=>{const at=n=>layout.points.filter(q=>q.name===n); return t.pair?t.pair.map(side=>side.flatMap(at)):[t.one.flatMap(at)]};
const amountOf=(t,k)=>{const side=pointsOf(t), q=side[side.length-1][0]; return q?q.position[k]-q.original[k]:0};     // the right-hand one tells
function moveThing(t,to){ // to: how far from where the game has it: [out from the middle, up, forward]
  const sides=pointsOf(t), d=[0,1,2].map(k=>to[k]-amountOf(t,k));
  sides.forEach((side,s)=>side.forEach(q=>{const old=[...q.position]; q.position[0]+=t.pair&&s===0?-d[0]:d[0]; q.position[1]+=d[1]; q.position[2]+=d[2]; q.position=q.position.map(v=>+v.toFixed(4)); wheelPointMoved(q,old)}));
  layoutDirty=true}
const wheelPlaces=()=>items.filter(i=>i.key==="WHEELOFFSET");
const layoutState=()=>JSON.stringify([layout.points.map(q=>q.position),riderWant,wheelPlaces().map(i=>i.values)]);
function keepLayout(){layoutUndo.push(layoutState()); if(layoutUndo.length>60) layoutUndo.shift()}
function setLayout(state){const [at,rider,wheels]=JSON.parse(state); layout.points.forEach((q,i)=>{q.position=at[i]}); wheelPlaces().forEach((i,k)=>{i.values=wheels[k]}); if(V3.model&&V3.model.wheels) rearApart().forEach((i,k)=>{V3.model.wheels[2+k].offset[0]=i.values[0]}); riderWant=rider; layoutDirty=true; mark()}
function rearApart(){return [2,3].map(k=>items.find(i=>i.id==="WHEELOFFSET#"+k)).filter(Boolean)}
function drawLayout(main){
  if(!layout){loadLayout().then(draw).catch(e=>say(e.message)); return}
  if(!riderWant) riderWant=[...(layout.rider||[0,0,0])];
  main.append(el("h2","","Layout"),el("p","note","Move what "+current+" is put together from. Click a dot in the picture and drag it, or pick a thing on the right and use its sliders. Left and right stay the same."));
  const page=el("div","tirepage"), left=el("div","tireview"), right=el("div","tireset"); page.append(left,right); main.append(page);
  const cv=el("canvas"); cv.width=1000; cv.height=750; left.append(cv); const ov=overlay(cv);
  left.append(viewButtons(V3,()=>draw3d()));
  const show=el("label","row"), sr=el("input"); sr.type="checkbox"; sr.checked=layoutRider; sr.onchange=()=>{layoutRider=sr.checked; seat()}; show.append(sr,"Show the rider"); left.append(show,el("div","note","Drag a dot to move it, drag anywhere else to turn, scroll to zoom."));
  Object.assign(V3,{cv,ov:null,gl:null,meshes:null,tex:{},rider:null,hover:-1,back:[.2,.225,.26],dist:Math.min(V3.dist,3),after:null,cageOver:null});
  const there=THINGS.filter(t=>!(t.hide&&(layout.hidden||[]).includes(t.hide))&&pointsOf(t).every(s=>s.length)&&!(t.key==="smoke"&&layout.smoke)&&!(t.key==="pipe"&&layout.smoke));
  if(!there.some(t=>t.key===thing)&&thing!=="rider") thing=there[0].key;
  const dots=()=>there.filter(t=>t.key!=="smoke"||thing==="smoke").flatMap(t=>pointsOf(t).map((side,s)=>{const q=side[0].position, w=[-q[0],q[1],q[2]]; return {t,s,w,at:projectW(w)}}));
  V3.after=()=>{const g=ov.getContext("2d"); g.clearRect(0,0,ov.width,ov.height); const all=dots();
    for(const d of all) if(d.at&&d.t.key!==thing&&d.t.key!==thingHover) dot(g,d.at,pointsOf(d.t).flat().some(moved)?"#ffd060":"#7fb4ff",6);
    for(const key of [thing,thingHover]) all.filter(d=>d.at&&d.t.key===key).forEach((d,i,same)=>dot(g,d.at,key===thing?"#f5821f":"#fff",9,i===same.length-1?d.t.label:""))};
  const seat=()=>{ // the rider sits where the game puts it; the vehicle is what moves (docs/vehicle-format.md)
    if(!layoutRider){V3.rider=null; draw3d(); return}
    (pose?Promise.resolve():loadPose()).then(async()=>{await loadRiderModel(); const P=poseJoints("leen_back",0); V3.rider={P,R:lastRot,shift:[0,1,2].map(k=>riderWant[k]-(layout.rider||[0,0,0])[k])}; draw3d()}).catch(e=>say(e.message))};
  const hit=e=>{const m=onCanvas(cv,e); let best=null, near=18*18; for(const d of dots()){if(!d.at) continue; const far=(d.at[0]-m[0])**2+(d.at[1]-m[1])**2; if(far<near){near=far; best=d}} return best};
  let turn=null, held=null;
  cv.onpointerdown=e=>{cv.setPointerCapture(e.pointerId); const d=hit(e); if(!d){turn=[e.clientX,e.clientY]; return} if(thing!==d.t.key){thing=d.t.key; panels(); draw3d()} held={d,from:[e.clientX,e.clientY],start:[0,1,2].map(k=>amountOf(d.t,k)),going:false}};
  cv.onpointerup=cv.onpointercancel=()=>{if(held&&held.going){panels(); drawNav()} turn=held=null};
  cv.onpointermove=e=>{
    if(turn){V3.yaw-=(e.clientX-turn[0])*.01; V3.pitch=clampTo(V3.pitch+(e.clientY-turn[1])*.01,-1.2,1.45); turn=[e.clientX,e.clientY]; draw3d(); return}
    if(!held){const d=hit(e), k=d?d.t.key:""; if(k!==thingHover){thingHover=k; draw3d()} cv.style.cursor=d?"move":""; return}
    if(!held.going){if(Math.hypot(e.clientX-held.from[0],e.clientY-held.from[1])<4) return; held.going=true; keepLayout()}
    const w=dragged(V3,e,held.from,held.d.w), deep=[0,1,2].reduce((m,k)=>Math.abs(V3.cam.f[k])>Math.abs(V3.cam.f[m])?k:m,0); w[deep]=0;
    const out=-w[0]*(held.d.t.pair&&held.d.s===0?-1:1); moveThing(held.d.t,[held.start[0]+(held.d.t.pair?out:0),held.start[1]+w[1],held.start[2]+w[2]].map(v=>clampTo(Math.round(v*200)/200,-1,1))); changed()};
  cv.onwheel=e=>{e.preventDefault(); V3.dist=clampTo(V3.dist*(e.deltaY>0?1.1:.9),.8,10); draw3d()};
  const changed=()=>{layoutDirty=true; say("Not saved yet"); const b=$("#savelayout"), u=$("#undolayout"); if(b) b.disabled=false; if(u) u.disabled=!layoutUndo.length; if(layoutRider&&V3.rider) V3.rider.shift=[0,1,2].map(k=>riderWant[k]-(layout.rider||[0,0,0])[k]); draw3d()};
  const cm=v=>(v>0?"+":"")+Math.round(v*100)+" cm";
  const slide=(p,label,get,set,lo,hi)=>{const l=el("label","slide"), r=el("input"), o=el("output"); r.type="range"; r.min=lo; r.max=hi; r.step=.005; r.value=get(); let going=false; const paint=()=>o.textContent=cm(get());
    r.oninput=()=>{if(!going){going=true; keepLayout()} set(parseFloat(r.value)); paint(); changed()}; r.onchange=()=>{going=false; drawNav()}; paint(); l.append(el("span","",label),r,o); p.append(l)};
  function panels(){
    const top=$("#main").scrollTop; right.textContent="";
    const what=el("div","panel"), chips=el("div","row"); what.append(el("h4","","What to move"),chips); right.append(what);
    for(const t of [...there,...((layout.rider||[]).some(v=>v)||riderWant.some(v=>v)?[{key:"rider",label:"Rider"}]:[])]){const b=el("button",t.key===thing?"on":"",(t.key==="rider"?riderWant.some(v=>v):pointsOf(t).flat().some(moved))?"\u25cf "+t.label:t.label); b.setAttribute("aria-pressed",t.key===thing); b.onclick=()=>{thing=t.key; if(thing==="rider"&&!layoutRider){layoutRider=true; sr.checked=true; seat()} panels(); draw3d()}; chips.append(b)}
    const box=el("div","panel"); right.append(box);
    if(thing==="rider"){box.append(el("h4","","Rider"),el("p","note","How far this vehicle was moved under the rider. The Rider pose page can now move the rider instead: put this back to 0 and use Hips there."));
      slide(box,"Up",()=>riderWant[1],v=>riderWant[1]=v,-1,1); slide(box,"Forward",()=>riderWant[2],v=>riderWant[2]=v,-1,1); slide(box,"Sideways",()=>riderWant[0],v=>riderWant[0]=v,-.6,.6)}
    else{const t=there.find(q=>q.key===thing); box.append(el("h4","",t.label));
      const part=k=>v=>{const to=[0,1,2].map(i=>amountOf(t,i)); to[k]=v; moveThing(t,to)};
      if(t.pair) slide(box,"Apart",()=>amountOf(t,0),part(0),-.4,.6); else if(t.key!=="rw") slide(box,"Sideways",()=>amountOf(t,0),part(0),-.6,.6);
      if(t.key==="rw"&&rearApart().length===2){const [a,b]=rearApart(); slide(box,"Apart",()=>Math.abs(b.values[0])-Math.abs(b.original[0]),v=>{for(const i of [a,b]) i.values[0]=+(Math.sign(i.original[0]||1)*(Math.abs(i.original[0])+v)).toFixed(4); V3.model.wheels[2].offset[0]=a.values[0]; V3.model.wheels[3].offset[0]=b.values[0]; mark()},-.3,.6)}
      slide(box,"Up",()=>amountOf(t,1),part(1),-.6,.8); slide(box,"Forward",()=>amountOf(t,2),part(2),-.8,.8);
      if(t.key==="rw"||t.key==="fw") box.append(el("p","note","This also changes how it drives: the wheels touch the ground where you see them."))}
    if(layout.smoke) box.append(el("p","note","The exhaust smoke follows the exhausts you added on the Parts page."));
    const back=el("div","row"), rb=el("button","","Put this back"); rb.onclick=()=>{keepLayout(); if(thing==="rider") riderWant=[0,0,0]; else{const t=there.find(q=>q.key===thing); pointsOf(t).flat().forEach(q=>{const old=[...q.position]; q.position=[...q.original]; wheelPointMoved(q,old)}); if(t.key==="rw") rearApart().forEach(i=>{i.values[0]=i.original[0]})} changed(); panels()}; back.append(rb); box.append(back);
    const acts=el("div","row"), save=el("button","primary","Save layout"), undo=el("button","","Undo"), all=el("button","","Put everything back"); save.id="savelayout"; save.disabled=!layoutDirty; save.onclick=saveLayout;
    undo.id="undolayout"; undo.disabled=!layoutUndo.length; undo.onclick=()=>{setLayout(layoutUndo.pop()); panels(); changed()};
    all.onclick=()=>{keepLayout(); layout.points.forEach(q=>{const old=[...q.position]; q.position=[...q.original]; wheelPointMoved(q,old)}); rearApart().forEach((i,k)=>{i.values[0]=i.original[0]; V3.model.wheels[2+k].offset[0]=i.values[0]}); riderWant=[0,0,0]; mark(); panels(); changed()}; acts.append(save,undo,all); right.append(acts);
    more("models","Use another vehicle's parts",swapPanel); more("blender","Replace a part with a model from Blender",blenderPanel); more("points","Every point, by its number",pointPanel);
    $("#main").scrollTop=top}
  function more(key,title,fill){const d=el("details","panel"), s=el("summary","",title); d.append(s); d.open=layoutMore===key; let full=false; const go=()=>{if(d.open&&!full){full=true; fill(d)}}; go(); d.ontoggle=()=>{layoutMore=d.open?key:layoutMore===key?"":layoutMore; go()}; right.append(d)}
  function swapPanel(d){
    d.append(el("p","note","This changes the vehicle at once; there is nothing to save."));
    for(const part of layout.parts){const l=el("label","slide"), s=el("select"); s.style.gridColumn="2 / 4"; s.append(new Option(part.own?"(changed) put its own back":"Its own","")); vehicleNames.filter(n=>n!==current).forEach(n=>s.append(new Option("From "+n,n)));
      s.onchange=async()=>{if(layoutDirty){say("Save the layout first."); s.value=""; return} try{await api("/api/swap-part",{name:current,part:part.part,source:s.value}); await loadLayout(); draw(); say("Part changed.")}catch(e){say(e.message)}}; l.append(el("span","",PART_FILE[part.part]||part.part),s); d.append(l)}}
  function blenderPanel(d){
    d.append(el("p","note","Download the part, change it in Blender, and bring it back as .obj, .glb or .gltf (Blender's usual settings: Y up, -Z forward). It is painted from this vehicle's picture. To add something new instead of replacing, use Import a model on the Parts page."));
    const which=el("select"); layout.parts.forEach(p=>which.append(new Option(PART_FILE[p.part]||p.part,p.part))); const l=el("label","slide"); which.style.gridColumn="2 / 4"; l.append(el("span","","Part"),which); d.append(l);
    const one=el("a","btn","Download this part"), all=el("a","btn","Download all"), aim=()=>{one.href="/api/export/part/"+encodeURIComponent(current)+"/"+which.value; one.download=current+"_"+which.value+".zip"}; which.onchange=aim; aim(); all.href="/api/export/vehicle/"+encodeURIComponent(current); all.download=current+"_parts.zip";
    const row=el("div","row"); row.append(one,all); d.append(row);
    const scale=el("input"); scale.type="number"; scale.step="0.1"; scale.value="1"; scale.style.width="70px"; const file=el("input"); file.type="file"; file.accept=".obj,.glb,.gltf"; file.multiple=true; file.title="Several at once: a file with a part's name in it (Body, FLMudguard...) goes to that part";
    file.onchange=()=>importParts([...file.files],which.value,parseFloat(scale.value)||1,layout.parts.map(p=>p.part)); const r2=el("div","row"); r2.append("Size \u00d7",scale,file,libPick.select("model","From library...",n=>fromLibrary(n,{type:"part",vehicle:current,part:which.value,scale:parseFloat(scale.value)||1},loadLayout))); d.append(r2)}
  function pointPanel(d){
    d.append(el("p","note","The game's own names, in metres: side, up, forward.")); d.append(syncBox());
    for(const q of layout.points){const r=el("div","pointrow"), n=el("span","",(moved(q)?"\u25cf ":"")+q.name); n.title=UNUSED[q.name]||""; if(UNUSED[q.name]) n.style.opacity=.5; r.append(n);
      [0,1,2].forEach(k=>{const i=el("input"); i.type="number"; i.step=".01"; i.value=(+q.position[k]).toFixed(3); i.setAttribute("aria-label",q.name+" "+["side","up","forward"][k]); i.onchange=()=>{const v=parseFloat(i.value); if(Number.isNaN(v)) return; keepLayout(); const old=[...q.position]; q.position[k]=v; wheelPointMoved(q,old); changed()}; r.append(i)}); d.append(r)}}
  panels(); load3d().then(()=>{draw3d(); seat()}).catch(e=>say(e.message))}
const PART_FILE={Body:"Body",Handlebars:"Handlebars",Exhaust:"Exhaust",FLWishbone:"Front left suspension",FRWishbone:"Front right suspension",RearTrailArm:"Swing arm",RearShock:"Rear shock",FLMudguard:"Front left fender",FRMudguard:"Front right fender",RLMudguard:"Rear left fender",RRMudguard:"Rear right fender"};
async function saveLayout(){
  try{say("Saving..."); if(dirty) await api("/api/vehicle/"+encodeURIComponent(current),{items:items.map(i=>({id:i.id,values:i.values}))}); // the wheel numbers that moved with the points
    await api("/api/layout/"+encodeURIComponent(current),{points:layout.points.map(p=>({name:p.name,position:p.position}))});
    if(riderWant&&riderWant.some((v,k)=>Math.abs(v-(layout.rider||[0,0,0])[k])>1e-6)) await api("/api/rider/"+encodeURIComponent(current),{offset:riderWant});
    dirty=false; items=(await api("/api/vehicle/"+encodeURIComponent(current))).items; layoutUndo=[]; riderWant=null;
    await loadLayout(); drawNav(); draw(); say("Layout saved. In the game, quit to the menu and start a race.")}catch(e){say("Not saved: "+e.message)}}
