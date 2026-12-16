// Putting library items on vehicles and riders, shared by those screens and the Library screen (which does it again
// when a file is replaced). The server reads models itself; pictures are read and resized here.
"use strict";
(() => {
  async function call(url,body){
    const r=await fetch(url,body===undefined?{}:{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify(body)});
    const j=await r.json(); if(!r.ok) throw new Error(j.error||r.status); return j}

  async function image(name){
    const r=await fetch("/api/library-file/"+encodeURIComponent(name)+"?t="+Date.now());
    if(!r.ok) throw new Error("the library has no "+name);
    return createImageBitmap(await r.blob())}

  // the picture at w x h as base64 RGBA; crop: fill the shape and cut off what does not fit
  function rgba(img,w,h,crop){
    const c=document.createElement("canvas"); c.width=w; c.height=h; const x=c.getContext("2d"); x.fillStyle="#000"; x.fillRect(0,0,w,h);
    if(crop){const k=Math.max(w/img.width,h/img.height); x.drawImage(img,(w-img.width*k)/2,(h-img.height*k)/2,img.width*k,img.height*k)}
    else x.drawImage(img,0,0,w,h);
    const d=x.getImageData(0,0,w,h).data; let s=""; for(let i=0;i<d.length;i+=32768) s+=String.fromCharCode(...d.subarray(i,i+32768)); return btoa(s)}

  // use: {type, and where it goes}; see library_apply in track_editor.py
  async function apply(name,use){
    const body={name,use};
    if(use.type==="paint"||use.type==="skin") Object.assign(body,{width:use.width,height:use.height,rgba:rgba(await image(name),use.width,use.height,false)});
    if(use.type==="face") body.rgba=rgba(await image(name),64,64,true);
    if(use.type==="shape"&&use.picture) body.picture={width:512,height:512,rgba:rgba(await image(use.picture),512,512,false)};
    return call("/api/library-apply",body)}

  // a drop-down of the library's models, pictures or songs; choosing one calls pick(name)
  function select(kind,label,pick){
    const s=document.createElement("select"); s.setAttribute("aria-label",label); s.add(new Option(label,""));
    call("/api/library-names").then(list=>{
      for(const i of list) if(i.kind===kind) s.add(new Option(i.name,i.name));
      if(s.options.length===1){s.add(new Option("No "+kind+"s in the Library yet","")); s.options[1].disabled=true}});
    if(pick) s.onchange=()=>{const name=s.value; if(name){s.value=""; pick(name)}};
    return s}

  window.libPick={apply,select,rgba};
})();
