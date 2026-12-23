"use strict";
// The Riders pages of the Studio: every added rider as a picture, one rider's pages, and the rider creator, where a rider
// is put together from choices (tools/rider_maker.py makes the shape and picture). Shares its helpers with
// vehicle_editor.html, which loads it.

const plainName=s=>s.replace(/_/g," ");
const riderAbout=c=>c.look?"Made here":c.new?"New rider":"Copy of "+plainName(c.base);
let riderTab="look", riderNew=false;

// ---- all riders ---------------------------------------------------------------------------------
function drawRiders(main){
  if(!riders){loadRiders().then(draw).catch(e=>say(e.message)); return}
  if(riderNew) return drawNewRider(main);
  const c=riders.copies.find(x=>x.name===riderOpen);
  if(c) return drawRider(main,c);
  riderOpen=null; maker=null;
  const room=riders.max-riders.copies.length, head=el("div","galleryhead"), add=el("button","primary big","+ New rider");
  add.disabled=!room; add.onclick=()=>{riderNew=true; maker=null; say(""); draw(); $("#main").scrollTop=0};
  head.append(el("h2","","Your riders"),add,el("small","",room?"Room for "+room+" more.":"All "+riders.max+" places are used. Delete one to make another."));
  const grid=el("div","cars riders"); main.append(head,grid);
  for(const r of riders.copies){
    const b=el("button","car"), img=el("img"), title=el("span","who"), face=el("img"), words=el("span");
    img.className="figure"; img.alt=r.name; if(riderPictures.has(r.name)) img.src=riderPictures.get(r.name);
    face.src="/api/rider-icon-png/"+encodeURIComponent(r.name)+"?t="+Date.now(); face.alt="";
    words.append(el("b","",plainName(r.name)),el("small","",riderAbout(r)));
    title.append(face,words); b.append(img,title); b.onclick=()=>openRider(r.name); grid.append(b);
    riderStill(r.name).then(url=>{riderPictures.set(r.name,url); img.src=url}).catch(()=>{img.alt="no picture"})}
  if(room){const b=el("button","car empty"); b.append(el("span","plus","+"),el("b","","New rider")); b.onclick=add.onclick; grid.append(b)}
  main.append(el("p","note","They stand after the game's own riders on the Rider Select page. Start the game, or quit to its menu, to see changes."))}
function openRider(name){riderOpen=name; riderNew=false; maker=null; const c=riders.copies.find(x=>x.name===name); riderTab=c&&(c.look||c.new&&!c.shape)?"look":"paint"; draw(); $("#main").scrollTop=0}
const leaveMaker=()=>!makerDirty()||confirm("Leave without saving this rider?");

// ---- one rider ----------------------------------------------------------------------------------
function drawRider(main,c){
  const head=el("div","riderhead"), back=el("button","","\u2039 All riders"), del=el("button","","Delete this rider");
  back.onclick=()=>{if(!leaveMaker()) return; riderOpen=null; maker=null; say(""); draw()};
  del.onclick=async()=>{if(!confirm("Delete the rider "+c.name+"? This cannot be undone.")) return;
    try{await api("/api/rider-delete/"+encodeURIComponent(c.name),{}); delete ratingDraft[c.name]; riderPictures.delete(c.name); riderOpen=null; maker=null; await loadRiders(); draw(); say("Deleted "+c.name+".")}catch(e){say(e.message)}};
  const ride=el("button","","\u25b6 Try in game"); ride.title="Starts the game in a race with this rider";
  ride.onclick=async()=>{if(makerDirty()){await makerSave(); if(makerDirty()) return} try{await api("/api/ride/"+encodeURIComponent(c.name),{}); say("The game is starting with "+plainName(c.name)+".")}catch(e){say(e.message)}};
  head.append(back,el("h2","",plainName(c.name)),el("small","",riderAbout(c)),ride,del);
  const tabs=el("div","tabs"); main.append(head,tabs);
  for(const [key,label] of [["look","Look"],["paint","Paint and face"],["shape","Shape from a file"],["ratings","Ratings and bio"]]){
    const b=el("button",riderTab===key?"on":"",label); b.setAttribute("aria-pressed",riderTab===key);
    b.onclick=()=>{if(riderTab===key||riderTab==="look"&&!leaveMaker()) return; if(riderTab==="look") maker=null; riderTab=key; draw()}; tabs.append(b)}
  if(riderTab==="look"){
    if(!c.look&&!maker&&(c.shape||!c.new)){ // it has a look the creator did not make
      const page=el("div","riderpage"), side=el("div","riderside"), panels=el("div","panels stack"); side.append(riderStage(c.name)); page.append(side,panels); main.append(page);
      const box=panel(panels,"Make a new look"), go=el("button","primary","Open the creator");
      box.append(el("p","note",(c.new?"This rider's shape came from a file.":"This rider looks like "+plainName(c.base)+", painted your way or not.")+" The creator replaces its body, clothes and face when you save. Nothing changes until then."),go);
      go.onclick=()=>startMaker(c,null).catch(e=>say(e.message)); return}
    if(!maker||maker.name!==c.name){startMaker(c,c.look).catch(e=>say(e.message)); return}
    return drawMaker(main)}
  const page=el("div","riderpage"), side=el("div","riderside"), panels=el("div","panels stack");
  side.append(riderStage(c.name),el("p","note","Drag to turn, scroll to zoom."));
  page.append(side,panels); main.append(page);
  if(riderTab==="paint"){riderLook(panels,c); if(c.shape) riderPaint(panels,c)}
  else if(riderTab==="shape") riderShape(panels,c);
  else riderStats(panels,c)}
// the one picture of a rider that has its own shape: out to a paint program and back
function riderPaint(parent,c){
  const box=panel(parent,"Its picture"), url="/api/rider-tex/"+encodeURIComponent(c.name)+"/"+encodeURIComponent("rider_"+c.name), img=el("img"), row=el("div","row"), out=el("a","btn","Save it as a file");
  img.src=url+"?t="+Date.now(); img.alt="The picture the rider is painted with"; img.className="skinpic"; out.href=url; out.download=c.name+".png";
  row.append(out,picker("Bring a painted one back...",p=>riderChange("/api/rider-paint/"+encodeURIComponent(c.name),{rgba:libPick.rgba(p,512,512,false)},"Painted. Start the game to see it.")));
  box.append(el("p","note","Paint logos, tattoos or a face of your own on it in any paint program, keep its size (512 x 512), and bring it back."+(c.look?" Saving the rider on the Look page paints it anew, so do that first.":"")),img,row)}

// ---- a new rider ----------------------------------------------------------------------------------
function drawNewRider(main){
  if(!maker||maker.name!==null){startMaker(null,null).catch(e=>say(e.message)); return}
  const head=el("div","riderhead"), back=el("button","","\u2039 All riders");
  back.onclick=()=>{if(!leaveMaker()) return; riderNew=false; maker=null; say(""); draw()};
  head.append(back,el("h2","","New rider")); main.append(head);
  drawMaker(main);
  const more=el("details","panel other"), sum=el("summary","","Other ways to start"), rows=el("div","otherways"); more.append(sum,rows); main.append(more);
  const way=(title,hint,button,url,body,tab,...controls)=>{const box=el("div"), row=el("div","row"), name=el("input"), go=el("button","",button);
    name.placeholder="Name"; name.maxLength=24; name.setAttribute("aria-label","Name of the new rider");
    go.onclick=async()=>{try{const made=await api(url,body(name.value)); await loadRiders(); openRider(made.name); riderTab=tab; draw(); say("Made "+made.name+".")}catch(e){say(e.message)}};
    name.onkeydown=e=>{if(e.key==="Enter") go.click()};
    row.append(...controls,name,go); box.append(el("b","",title),el("p","note",hint),row); rows.append(box)};
  const sel=el("select"); sel.setAttribute("aria-label","Rider to copy"); for(const r of riders.originals){const o=el("option","",plainName(r.name)); o.value=r.name; sel.append(o)}
  way("A copy of one of the game's riders","Same face, clothes and ratings, each yours to change.","Copy","/api/rider-copy",name=>({base:sel.value,name}),"paint",sel);
  way("A model from Blender","A plain figure to put your own .glb or .obj on.","Create","/api/rider-new",name=>({name}),"shape")}

// ---- the creator ----------------------------------------------------------------------------------
let maker=null, makerInfo=null;           // {name, spec, saved, undo, page, title, model}
const makerDirty=()=>!!maker&&maker.touched&&JSON.stringify(maker.spec)!==maker.saved;
const PEOPLE=["oval","round","square","long","block"];
// Pages: [key, title, what is on it, where the camera looks (height, distance, turn)]. A line of a page is a choice, "colours", ...
const MAKER_PAGES=[
  ["start","Characters",[["presets"]],[-.1,2.75,.45]],
  ["body","Body",[["sliders",["weight","muscle","shoulders","hips","bust","headSize","handSize","footSize"]],["colours",["skin"]]],[-.1,2.75,.45]],
  ["head","Face",[["choice","head","Head"],["colours",["skin","eye"]],["choice","eyes","Eyes"],["choice","mouth","Mouth"],["choice","nose","Nose"]],[.62,.86,.45]],
  ["hair","Hair",[["choice","hair","Hair"],["colours",["hairColor"]],["choice","beard","Beard"]],[.6,.98,.55]],
  ["hat","Hats and glasses",[["choice","hat","Hat or helmet"],["colours",["hatColor","hatTrim"]],["choice","eyewear","Glasses and masks"]],[.64,1.02,.55]],
  ["top","Top",[["choice","top","Top"],["colours",["topColor","topTrim"]],["choice","print","Pattern"],["number"]],[.2,1.35,.45]],
  ["bottom","Legs and shoes",[["choice","bottom","Bottom"],["colours",["bottomColor","bottomTrim"]],["choice","shoes","Shoes"],["colours",["shoeColor","shoeTrim"]]],[-.55,1.45,.45]],
  ["gloves","Gloves",[["choice","gloves","Gloves"],["colours",["gloveColor"]],["sliders",["handSize"]]],[.0,1.5,.45]],
  ["extras","Extras",[["extras"],["colours",["extraColor","extraTrim"]]],[-.1,2.4,.45]]];
const TILE_VIEW={head:[.62,.8,.45],eyes:[.6,.5,.2],mouth:[.56,.42,.2],nose:[.58,.44,.75],hair:[.6,.95,.8],beard:[.54,.62,.5],hat:[.66,1.0,.5],eyewear:[.61,.6,.5],top:[.18,1.25,.45],print:[.18,1.05,.3],bottom:[-.55,1.35,.45],shoes:[-.92,.62,.7],gloves:[.0,1.5,.45],presets:[-.12,2.45,.45]};
const EXTRA_VIEW={cape:[-.0,2.2,2.6],backpack:[.2,1.5,2.6],jetpack:[.2,1.5,2.6],wings:[.2,2.1,2.9],tail:[.0,1.6,2.3],sword:[.2,1.6,2.8],guitar:[.2,1.6,2.8],horns:[.66,.9,.45],bunny:[.7,1.1,.45],earrings:[.58,.6,.8],kneepads:[-.5,1.0,.45],belt:[.05,1.0,.3],pads:[.35,1.2,.45],scarf:[.35,1.0,.35],chain:[.35,.9,.2],tie:[.3,1.0,.2]};
const TONES={skin:["#f6d7bd","#ecbf9a","#d9a27c","#bd8159","#96603c","#6e4327","#4a2c1a","#7cc06a","#6aa8d8","#c9ced4"],hairColor:["#1c1410","#4a2f1d","#8a5a30","#c89040","#e8cf8a","#b04a20","#9a9a9a","#f0f0f0","#d030a0","#2a70d8","#30a060"],
  eye:["#4a7ab0","#5a8a4a","#5a3a20","#707880","#c03030","#8040c0"]};
const CLOTH=["#d02828","#e07020","#f0c030","#3aa040","#2a9ad8","#2a56c0","#6a3ab0","#e06aa8","#7a5030","#f0f0f0","#8a9098","#22252a"];

async function startMaker(c,look){
  if(!makerInfo) makerInfo=await api("/api/rider-maker");
  const spec=structuredClone(look||makerInfo.presets.racer.spec);
  maker={name:c?c.name:null,isCopy:!!c&&!c.new,spec,saved:look?JSON.stringify(spec):"",touched:!look&&!!c,undo:[],redo:[],page:look?"body":"start",title:"",model:null,wanted:0,shown:0};
  draw(); await makerView()}
// Asks for the drawing of the choices as they are now; while one is on its way, only the newest is asked for after it.
// On the face and hair pages the hat and glasses are off, to see what is being changed.
const makerSeen=m=>m.page==="head"?{...m.spec,hat:"none",eyewear:"none"}:m.page==="hair"?{...m.spec,hat:"none"}:m.spec;
async function makerView(){
  const m=maker; if(!m) return; m.wanted++;
  if(m.busy) return; m.busy=true;
  try{while(maker===m&&m.shown<m.wanted){const n=m.wanted, res=await api("/api/rider-maker-view",{spec:makerSeen(m),pose:makerPose}); m.model=res; if(maker===m) await showMade(res); m.shown=n}}
  catch(e){say(e.message); m.shown=m.wanted} finally{m.busy=false}
  const count=$("#maker-count"); if(count&&m.model){const over=m.model.triangles>m.model.most; count.textContent=over?"Too much on this rider: take an extra off.":""}}
let makerPose="stand";
async function showMade(res){ // swapped in one go, so the picture never flashes grey
  const img=new Image(); img.src=res.picture; await img.decode();
  if(!maker) return;
  if(!RV.gl) begin3d(RV,[0,0,0]); if(!RV.gl) return;
  const gl=RV.gl; free3d(RV); RV.name="\u0000maker"; RV.model=res;
  const t=gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D,t); gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL,false); gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,gl.RGBA,gl.UNSIGNED_BYTE,img);
  gl.generateMipmap(gl.TEXTURE_2D); gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR_MIPMAP_LINEAR); RV.tex.made={gl:t,ready:true}; RV.redraw()}
function makerCamera(view,turn=true){RV.at=[0,view[0],0]; RV.dist=view[1]; if(turn){RV.yaw=view[2]; RV.pitch=.06} RV.redraw()}
function makerSet(changes,quiet){ // one step for Undo; a slider or colour being dragged stays one step
  const m=maker, now=Date.now(), key=Object.keys(changes).join();
  if(!(quiet&&m.lastKey===key&&now-m.lastAt<900)) {m.undo.push(JSON.stringify(m.spec)); if(m.undo.length>100) m.undo.shift()}
  m.lastKey=quiet?key:""; m.lastAt=now; m.redo=[]; m.touched=true; m.spec={...m.spec,...changes}; makerButtons(); makerView()}
function makerStep(from,to){const m=maker; if(!m[from].length) return; m[to].push(JSON.stringify(m.spec)); m.spec=JSON.parse(m[from].pop()); m.lastKey=""; draw(); makerView()}
function makerButtons(){const u=$("#maker-undo"), r=$("#maker-redo"), s=$("#maker-save"); if(!u) return; u.disabled=!maker.undo.length; r.disabled=!maker.redo.length; if(maker.name) s.disabled=!makerDirty(); s.textContent=maker.name===null?"Create rider":makerDirty()?"Save look":"Saved"}

function drawMaker(main){
  const m=maker, bar=el("div","makerbar"), page=el("div","riderpage"), side=el("div","riderside maker"), right=el("div","makerside"); main.append(bar,page); page.append(side,right);
  if(m.name===null){const name=el("input"); name.id="maker-name"; name.placeholder="Rider's name"; name.maxLength=24; name.value=m.title; name.setAttribute("aria-label","Rider's name"); name.oninput=()=>{m.title=name.value}; name.onkeydown=e=>{if(e.key==="Enter") save.click()}; bar.append(name)}
  const button=(id,label,act,cls)=>{const b=el("button",cls||"",label); b.id=id; b.onclick=act; bar.append(b); return b};
  const save=button("maker-save","",makerSave,"primary");
  button("maker-undo","Undo",()=>makerStep("undo","redo")); button("maker-redo","Redo",()=>makerStep("redo","undo"));
  button("maker-any","\u2684 Surprise me",async()=>{try{const res=await api("/api/rider-maker-view",{any:true,pose:makerPose}); makerSet(res.spec); draw()}catch(e){say(e.message)}});
  makerButtons();
  side.append(stageCanvas()); if(m.model) RV.redraw();
  const views=el("div","row"); for(const [label,yaw] of [["Front",0],["Corner",.45],["Side",Math.PI/2],["Back",Math.PI]]){const b=el("button","",label); b.onclick=()=>{RV.yaw=yaw; RV.pitch=.06; RV.redraw()}; views.append(b)}
  const near=el("button","","Face"), whole=el("button","","Whole"); near.onclick=()=>makerCamera([.62,.86],false); whole.onclick=()=>makerCamera([-.1,2.75],false); views.append(near,whole);
  const seat=el("button",makerPose==="ride"?"on":"","Riding"); seat.title="See it in a riding seat"; seat.setAttribute("aria-pressed",makerPose==="ride"); seat.onclick=()=>{makerPose=makerPose==="ride"?"stand":"ride"; seat.classList.toggle("on",makerPose==="ride"); makerView()}; views.append(seat);
  side.append(views,el("p","note","Drag to turn, scroll to zoom.")); const count=el("p","warn"); count.id="maker-count"; side.append(count);
  const tabs=el("div","tabs wrap"); right.append(tabs); const here=MAKER_PAGES.find(p=>p[0]===m.page);
  for(const [key,label,,view] of MAKER_PAGES){const b=el("button",key===m.page?"on":"",label); b.setAttribute("aria-pressed",key===m.page); b.onclick=()=>{const was=JSON.stringify(makerSeen(m)); m.page=key; makerCamera(view); draw(); if(JSON.stringify(makerSeen(m))!==was) makerView()}; tabs.append(b)}
  if(makerSeen(m)!==m.spec&&(m.spec.hat!=="none"||m.page==="head"&&m.spec.eyewear!=="none")) right.append(el("p","note","The hat"+(m.page==="head"?" and glasses are":" is")+" off on this page, so you can see the changes."));
  const token=m.token={};                     // tiles of a page left behind are not drawn any more
  for(const [what,arg,title] of here[2]) makerParts[what](right,arg,title,token)}

const makerTile=(grid,label,on,act)=>{const b=el("button","tirecard"+(on?" on":"")), img=el("img"); img.alt=""; b.append(img,el("b","",label)); b.setAttribute("aria-pressed",on); b.onclick=act; grid.append(b); return [b,img]};
const makerStill=(spec,view,w=240,h=240)=>api("/api/rider-maker-view",{spec}).then(res=>shot({name:"made",model:res,texData:{made:res.picture},at:[0,view[0],0],dist:view[1],yaw:view[2],pitch:.06,width:w,height:h},renderRider));
let tileTurn=Promise.resolve();
const tilePictures=new Map();
function tilePicture(img,spec,view,token,w,h){ // one after the other, so the big view stays quick
  const key=JSON.stringify([spec,view]); if(tilePictures.has(key)){img.src=tilePictures.get(key); return}
  tileTurn=tileTurn.then(async()=>{if(!maker||maker.token!==token) return; if(maker.busy) await new Promise(ok=>setTimeout(ok,120));
    const url=await makerStill(spec,view,w,h); if(tilePictures.size>300) tilePictures.delete(tilePictures.keys().next().value); tilePictures.set(key,url); img.src=url}).catch(()=>{})}
// what choosing a head changes with it: an animal's fur, a skull without hair, and a person's again afterwards
function headChange(value){
  const s=maker.spec, was=makerInfo.headStyle[s.head]||{}, style=makerInfo.headStyle[value]||{}, back={};
  for(const k of Object.keys(was)) if(JSON.stringify(s[k])===JSON.stringify(was[k])) back[k]=makerInfo.plain[k];
  return {...back,...style,head:value}}
const makerParts={
  presets(parent,_a,_t,token){
    parent.append(el("p","note","Start from one of these, then change anything on the other pages."));
    const grid=el("div","tirecards people"); parent.append(grid);
    for(const [key,p] of Object.entries(makerInfo.presets)){const [,img]=makerTile(grid,p.label,JSON.stringify(p.spec)===JSON.stringify(maker.spec),()=>{makerSet(structuredClone(p.spec)); draw()}); tilePicture(img,p.spec,TILE_VIEW.presets,token,240,320)}},
  choice(parent,key,title,token){
    parent.append(el("h3","part",title)); const grid=el("div","tirecards small"); parent.append(grid);
    const change=v=>key==="head"?headChange(v):{[key]:v}, tiles=[];
    for(const [value,label] of Object.entries(makerInfo.choices[key])){
      const pair=makerTile(grid,label,maker.spec[key]===value,()=>{makerSet(change(value)); if(key==="head") return draw(); for(const [b,v] of tiles){b.classList.toggle("on",v===value); b.setAttribute("aria-pressed",v===value)}});
      tiles.push([pair[0],value]);
      const seen={...maker.spec,...change(value)};      // nothing in the way of what is chosen here
      if(["head","eyes","mouth","nose","hair","beard"].includes(key)) Object.assign(seen,{hat:"none"},key==="hair"?{}:{eyewear:"none"},key==="mouth"?{beard:"none"}:{});
      if(key==="print"||key==="top") seen.extras=[]; if(key==="top"&&value!=="robe") seen.bottom=maker.spec.bottom;
      if(key==="shoes"&&seen.bottom==="long") seen.bottom="pants"; if(["shoes","bottom"].includes(key)&&seen.top==="robe") seen.top="long";
      tilePicture(pair[1],seen,TILE_VIEW[key],token)}},
  colours(parent,keys){
    const box=el("div","colourrows"); parent.append(box);
    for(const key of keys){const row=el("div","colourrow"), pick=el("input"); pick.type="color"; pick.value=maker.spec[key]; pick.id="maker-"+key; pick.oninput=()=>makerSet({[key]:pick.value},true);
      const l=el("label","",makerInfo.colours[key]); l.htmlFor=pick.id; row.append(l,pick);
      for(const c of TONES[key]||CLOTH){const b=el("button","chip"); b.style.background=c; b.title=c; b.setAttribute("aria-label",makerInfo.colours[key]+" "+c); b.onclick=()=>{pick.value=c; makerSet({[key]:c})}; row.append(b)}
      box.append(row)}},
  sliders(parent,keys){
    const box=el("div","sliderrows"); parent.append(box);
    for(const key of keys){const [label,low,high]=makerInfo.sliders[key], i=el("input"), l=el("label","",label), zero=el("button","reset","\u21ba"); i.type="range"; i.min=low; i.max=high; i.step=.01; i.value=maker.spec[key]; i.id="maker-"+key; l.htmlFor=i.id;
      i.oninput=()=>makerSet({[key]:+i.value},true); zero.title="Back to the middle"; zero.onclick=()=>{i.value=makerInfo.plain[key]; makerSet({[key]:+i.value})}; box.append(l,i,zero)}},
  number(parent){const row=el("div","row"), i=el("input"), l=el("label","","Number on it "); i.id="maker-number"; i.maxLength=2; i.inputMode="numeric"; i.style.width="60px"; i.value=maker.spec.number; i.oninput=()=>{i.value=i.value.replace(/\D/g,""); makerSet({number:i.value},true)}; l.append(i);
    row.append(l,el("small","","For jerseys, T-shirts, long sleeves, tank tops and hoodies.")); parent.append(row)},
  extras(parent,_a,_t,token){
    parent.append(el("p","note","Choose as many as you like. They share two colors.")); const grid=el("div","tirecards small"); parent.append(grid);
    for(const [key,label] of Object.entries(makerInfo.extras)){
      const [b,img]=makerTile(grid,label,maker.spec.extras.includes(key),()=>{const on=!maker.spec.extras.includes(key); makerSet({extras:on?[...maker.spec.extras,key]:maker.spec.extras.filter(e=>e!==key)}); b.classList.toggle("on",on); b.setAttribute("aria-pressed",on)});
      const seen={...maker.spec,extras:[key]}; if(["horns","bunny"].includes(key)) seen.hat="none"; tilePicture(img,seen,EXTRA_VIEW[key],token)}}};

async function makerSave(){
  const m=maker, fresh=m.name===null, button=$("#maker-save");
  if(fresh&&!m.title.trim()){say("Give the rider a name first."); $("#maker-name").focus(); return}
  button.disabled=true; say("Saving...");
  try{
    const big=await makerStill(m.spec,[.63,.72+.18*(m.spec.headSize-1)+(["wizard","top","chef"].includes(m.spec.hat)?.16:0),.3],256,256), face=new Image(); face.src=big; await face.decode();
    const sent=JSON.stringify(m.spec), res=await api("/api/rider-make",{name:fresh?m.title.trim().replace(/\s+/g,"_"):m.name,new:fresh,spec:m.spec,icon:libPick.rgba(face,64,64,true)});
    m.saved=sent; m.touched=JSON.stringify(m.spec)!==sent; riderPictures.delete(res.name); await loadRiders();
    if(fresh){m.name=res.name; riderNew=false; riderOpen=res.name; riderTab="look"}
    draw(); say((fresh?"Made ":"Saved ")+plainName(res.name)+". Start the game, or quit to its menu, to see it on Rider Select.")}
  catch(e){say("Not saved: "+e.message); makerButtons(); button.disabled=false}}
addEventListener("keydown",e=>{if(!maker||!(e.ctrlKey||e.metaKey)||/^(INPUT|TEXTAREA)$/.test(e.target.tagName)&&e.target.type==="text") return;
  const k=e.key.toLowerCase(); if(k==="z"){e.preventDefault(); e.shiftKey?makerStep("redo","undo"):makerStep("undo","redo")} else if(k==="y"){e.preventDefault(); makerStep("redo","undo")} else if(k==="s"){e.preventDefault(); makerSave()}});
