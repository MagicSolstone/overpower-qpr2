"use strict";
// Undo and redo for every page of the vehicle Studio: Ctrl+Z, Ctrl+Y (or Ctrl+Shift+Z) and the two buttons at the top.
// Each page has its own steps, so a step back is always something you can see. A page is noted whole after each thing done
// on it (a drag, a slider let go, a click), and a step is the difference between two notes. The poses and animations
// (posing.js, moves.js) note their own steps before each change, as choosing another pose there is not a change.
// Shares vehicle_editor.html's variables.

const Undo=(()=>{
  const MOST=100, clear=()=>{pages={}; whose=current; paint_()};
  let pages={}, whose="", down=false, again=null;      // again: how the page open now shows itself after a step
  const text=v=>JSON.stringify(v), pictures=[];        // pictures brought in on the Paint page
  // now: the page's state in parts (null: not loaded); put: the other way; dirty(on): whether there is something to save
  const KINDS={
    numbers:{now:()=>({items:items.length?items.map(i=>i.values):null,points:layout?layout.points.map(p=>p.position):null,rider:layout&&riderWant||null}),
      put(s){if(s.items) items.forEach((it,k)=>{it.values=copyOf(s.items[k])}); if(s.points&&layout) layout.points.forEach((p,k)=>{p.position=[...s.points[k]]}); if(s.rider&&layout) riderWant=[...s.rider];
        if(V3.model&&V3.model.wheels) rearApart().forEach((i,k)=>{V3.model.wheels[2+k].offset[0]=i.values[0]})},
      dirty(on,parts){dirty=on; if(layout) layoutDirty=parts.includes("points")||parts.includes("rider")}},
    parts:{now:()=>({spec:bolts?boltSpec:null}),put(s){boltSpec=copyOf(s.spec); if(boltPick>=boltSpec.parts.length) boltPick=-1},dirty(on){boltsDirty=on}},
    tires:{now:()=>({spec:tires?[tireSpec]:null}),put(s){tireSpec=copyOf(s.spec[0]); if(!tireSpec){++tireAsk; V3.texData=null}},dirty(on){tireDirty=on}},
    engine:{now:()=>({spec:engine?[engineSpec]:null}),put(s){engineSpec=copyOf(s.spec[0]); if(engineSpec) Rev.dials(); else Rev.stop()},dirty(on){engineDirty=on}},
    card:{now:()=>({card:card?{name:card.name,ratings:card.ratings,menuModel:card.menuModel||"",unlock:card.unlock||""}:null}),put(s){Object.assign(card,copyOf(s.card))},dirty(){}},
    paint:{now(){if(!paint||!paintImg) return {paint:null}; let n=pictures.indexOf(paintImg); if(n<0) n=pictures.push(paintImg)-1; return {paint:[paintNew?n:-1,paintHue,paintSat,paintLight,paintSwaps]}},
      put(s){const [n,h,sat,l,swaps]=s.paint; if(n>=0) paintImg=pictures[n]; else if(paintNew) paintImg=null; paintNew=n>=0; paintHue=h; paintSat=sat; paintLight=l; paintSwaps=copyOf(swaps); paintPick=null},dirty(){}}};
  const OWN={pose:{back:()=>undoPose(),on:()=>redoPose(),left:()=>poseUndo.length,right:()=>poseRedo.length},moves:{back:()=>undoMove(),on:()=>redoMove(),left:()=>moveUndo.length,right:()=>moveRedo.length}};
  const open=()=>{if(STUDIO_SECTION!=="vehicles"||document.body.classList.contains("plain")||!current) return ""; const N=GROUPS.length;
    if($("#find").value.trim()) return "numbers"; return ({[PARTS_GROUP]:"parts",[TIRE_GROUP]:"tires",[ENGINE_GROUP]:"engine",[N+2]:"paint",[N+3]:"pose",[MOVES_GROUP]:"moves",[N+1]:"card"})[group]||"numbers"};
  const page=k=>pages[k]||(pages[k]={last:null,saved:{},back:[],on:[]});
  function note(kind=open()){ // what is different from the last note becomes a step
    if(whose!==current) clear(); const K=KINDS[kind]; if(!K) return; const p=page(kind), now=K.now(); let changed=false; const was={...(p.last||{})};
    p.last=p.last||{}; for(const part in now){if(now[part]===null) continue; const t=text(now[part]); if(p.last[part]===undefined){p.last[part]=t; if(p.saved[part]===undefined) p.saved[part]=t} else if(p.last[part]!==t){p.last[part]=t; changed=true}}
    if(changed){p.back.push(was); if(p.back.length>MOST) p.back.shift(); p.on=[]} paint_()}
  function saved(){ // everything as it is now is what is kept: numbers may have come back rounded
    if(whose!==current){clear(); return} for(const kind in KINDS){const p=pages[kind]; if(!p) continue; const now=KINDS[kind].now(); for(const part in now) if(now[part]!==null){p.last=p.last||{}; p.last[part]=p.saved[part]=text(now[part])}} paint_()}
  function put(kind,p,state){
    const K=KINDS[kind], s={}; for(const part in state) s[part]=JSON.parse(state[part]); K.put(s); p.last={...p.last,...state};
    const other=Object.keys(p.last).filter(k=>p.saved[k]!==undefined&&p.saved[k]!==p.last[k]), clean=!other.length; K.dirty(!clean,other); say(clean?"":"Not saved yet");
    const top=$("#main").scrollTop; if(again) again(); else draw(); $("#main").scrollTop=top; drawNav(); paint_()}
  function step(from,to){
    if(down) return; const kind=open(), own=OWN[kind]; if(!kind) return;
    if(own){if(from==="back"?!own.left():!own.right()) return; stopPoseAnim(); stopKeyAnim(); stopMove(); from==="back"?own.back():own.on(); if(again) again(); drawNav(); paint_(); return}
    note(kind); const p=page(kind); if(!p[from].length) return; p[to].push({...p.last}); put(kind,p,p[from].pop())}
  const back=()=>step("back","on"), on=()=>step("on","back");
  function paint_(){const kind=open(), own=OWN[kind], p=pages[kind], left=own?own.left():p?p.back.length:0, right=own?own.right():p?p.on.length:0;
    for(const b of document.querySelectorAll("[data-undo]")) b.disabled=!left; for(const b of document.querySelectorAll("[data-redo]")) b.disabled=!right}
  const button=()=>{const b=el("button","","Undo"); b.dataset.undo=""; b.title="Ctrl+Z"; b.onclick=back; const p=pages[open()], own=OWN[open()]; b.disabled=!(own?own.left():p&&p.back.length); return b};
  // Before and after everything done with the mouse or keyboard. A slider or a drag is one step: nothing is noted while the button is down.
  const typing=e=>/^(INPUT|TEXTAREA)$/.test(e.tagName)&&!/^(range|checkbox|radio|color|file|button)$/.test(e.type);
  let typed="";
  addEventListener("pointerdown",()=>{if(!down) note(); down=true},true);
  for(const up of ["pointerup","pointercancel"]) addEventListener(up,()=>{down=false; setTimeout(note)},true);
  for(const done of ["click","change"]) addEventListener(done,()=>setTimeout(()=>{if(!down) note()}));
  addEventListener("focusin",e=>{if(typing(e.target)) typed=e.target.value});
  addEventListener("keydown",e=>{
    if(!(e.ctrlKey||e.metaKey)||e.altKey||!open()) return; const k=e.key.toLowerCase(), redo=k==="y"||k==="z"&&e.shiftKey; if(k!=="z"&&k!=="y") return;
    if(typing(e.target)&&(e.target.value!==typed||e.target.id==="find")) return;         // letters just typed: the box's own undo
    e.preventDefault(); redo?on():back()});
  addEventListener("load",()=>{$("#undoall").onclick=back; $("#redoall").onclick=on});
  return {forgetPaint(){delete pages.paint},back,on,note,saved,clear,button,paint:paint_,page(redraw){again=redraw; setTimeout(note)}}})();
