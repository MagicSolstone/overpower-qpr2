"use strict";
// Sounds: the game's own clips as pictures of their waves, and your own put in their place, cut and made as loud as you
// like first (docs/sound.md, "The banks"). Shares vehicle_editor.html's variables.

let sounds=null, soundBank="Riders", soundPut=null, soundFind="";      // soundPut: {n, from, wave, rate, start, end, gain} being cut
async function loadSounds(){sounds=await api("/api/sounds")}
const soundWaves=new Map();                                             // address: {data, rate}
async function soundWave(url){ // a clip as numbers from -1 to 1; the server's files are plain 16-bit
  if(!soundWaves.has(url)) soundWaves.set(url,fetch(url).then(async r=>{if(!r.ok) throw new Error("the sound could not be read"); const v=new DataView(await r.arrayBuffer()); let at=12, rate=44100, data=new Float32Array(0);
    while(at+8<=v.byteLength){const id=v.getUint32(at), size=v.getUint32(at+4,true); if(id===0x666d7420) rate=v.getUint32(at+12,true); if(id===0x64617461){data=new Float32Array(Math.min(size,v.byteLength-at-8)>>1); for(let i=0;i<data.length;i++) data[i]=v.getInt16(at+8+i*2,true)/32768} at+=8+size+(size&1)}
    return {data,rate}}));
  return soundWaves.get(url)}
async function soundDecoded(bytes,rate){ // your file, one channel, at the clip's rate
  const heard=await new OfflineAudioContext(1,1,rate).decodeAudioData(bytes);
  if(heard.duration>600) throw new Error("that is longer than ten minutes: use a sound, not a whole recording");
  const out=new OfflineAudioContext(1,Math.max(1,Math.ceil(heard.duration*rate)),rate), source=out.createBufferSource();
  source.buffer=heard; source.connect(out.destination); source.start(); return (await out.startRendering()).getChannelData(0)}
const soundLoud=(d,a=0,b=d.length)=>{let peak=0; for(let i=a;i<b;i++) peak=Math.max(peak,Math.abs(d[i])); if(!peak) return 0; let sum=0, n=0; for(let i=a;i<b;i++) if(Math.abs(d[i])>peak*.05){sum+=d[i]*d[i]; n++} return Math.sqrt(sum/n)};
function soundEnds(d){ // without the silence before and after
  let peak=0; for(const v of d) peak=Math.max(peak,Math.abs(v)); const quiet=peak*.02; let a=0, b=d.length; while(a<b&&Math.abs(d[a])<=quiet) a++; while(b>a&&Math.abs(d[b-1])<=quiet) b--; return peak?[a,b]:[0,d.length]}
function soundDraw(cv,d,colour,from=0,to=d.length,gain=1){
  const w=cv.width=Math.max(60,Math.round(cv.clientWidth*devicePixelRatio)), h=cv.height=Math.max(20,Math.round(cv.clientHeight*devicePixelRatio)), g=cv.getContext("2d"); g.clearRect(0,0,w,h);
  for(let x=0;x<w;x++){const a=Math.floor(x*d.length/w), b=Math.max(a+1,Math.floor((x+1)*d.length/w)); let lo=0, hi=0; for(let i=a;i<b;i++){lo=Math.min(lo,d[i]); hi=Math.max(hi,d[i])} const on=a>=from&&a<to, k=on?gain:1;
    g.fillStyle=on?colour:"#39414a"; const y=h/2-Math.min(1,hi*k)*h*.48, z=h/2-Math.max(-1,lo*k)*h*.48; g.fillRect(x,y,1,Math.max(devicePixelRatio,z-y))}}

// one player: a second press stops it
const Clip=(()=>{let ctx=null, now=null, turn=0;
  const stop=()=>{turn++; if(!now) return; const was=now; now=null; was.source.onended=null; try{was.source.stop()}catch(e){} cancelAnimationFrame(was.frame); was.done()};
  async function play(d,rate,gain,line,done){stop(); const mine=turn; ctx=ctx||new AudioContext(); await ctx.resume(); if(mine!==turn||!d.length) return done(); const b=ctx.createBuffer(1,d.length,rate), out=b.getChannelData(0); for(let i=0;i<d.length;i++) out[i]=Math.max(-1,Math.min(1,d[i]*gain));
    const s=ctx.createBufferSource(); s.buffer=b; s.connect(ctx.destination); const t=ctx.currentTime, me=now={source:s,done,frame:0}; s.onended=()=>{if(now===me) stop()}; s.start();
    const step=()=>{if(now!==me) return; line(Math.min(1,(ctx.currentTime-t)/b.duration)); me.frame=requestAnimationFrame(step)}; step()}
  return {play,stop}})();

async function soundSend(body,done){
  try{sounds=await api("/api/sound",body); if(body.pcm||body.reset) soundWaves.clear(); say(done); draw()}catch(e){say("Not done: "+e.message)}}
function soundPicture(cv,line,button,name,get){ // a wave that plays when it is pressed
  const go=async()=>{if(button.dataset.on){Clip.stop(); return} try{const {data,rate,gain=1}=await get(); button.dataset.on="1"; button.textContent="\u25a0"; line.hidden=false; await Clip.play(data,rate,gain,t=>line.style.left=t*100+"%",()=>{delete button.dataset.on; button.textContent="\u25b6"; line.hidden=true})}catch(e){say(e.message)}};
  button.onclick=go; button.title="Play "+name; button.setAttribute("aria-label","Play "+name); return go}

function drawSounds(main){
  if(!sounds){loadSounds().then(draw).catch(e=>say(e.message)); return}
  Clip.stop();
  main.append(el("h2","","Sounds"),el("p","note","Press a sound to hear it. Replace it with one of yours: cut it and set how loud it is first. Start the game after a change. Only sounds you are allowed to use belong here."));
  const bank=sounds.banks.find(b=>b.id===soundBank)||sounds.banks[0];
  if(!bank){main.append(el("p","note","The sounds were not found in your game folder.")); return}
  const tabs=el("div","row soundtabs");
  for(const b of sounds.banks){const n=b.clips.filter(c=>c.changed).length, t=el("button",b===bank?"primary":"",b.label+(n?" \u00b7 "+n+" yours":"")); t.setAttribute("aria-pressed",b===bank);
    t.onclick=()=>{soundBank=b.id; soundPut=null; draw()}; tabs.append(t)}
  main.append(tabs);
  if(bank.id==="Vehicles"){const p=el("p","note","These are shared by every vehicle. To give one vehicle an engine of its own, use its "), go=el("button","linklike","Engine sound page"); go.onclick=()=>location.href="/vehicles"; p.append(go,"."); main.append(p)}
  if(bank.clips.length>8){const find=el("input"); find.type="search"; find.placeholder="Find by name"; find.value=soundFind; find.setAttribute("aria-label","Find a sound by name"); find.oninput=()=>{soundFind=find.value; sift()}; main.append(find)}
  const grid=el("div","sounds"), cards=[]; main.append(grid);
  const sift=()=>{const q=bank.clips.length>8?soundFind.trim().toLowerCase():""; for(const [c,card] of cards) card.hidden=!!q&&!(c.label+" "+c.known+" "+c.from+" sound "+(c.n+1)).toLowerCase().includes(q)};
  const waits=[];
  for(const c of bank.clips){
    const at={bank:bank.id,n:c.n}, url="/api/sound/"+bank.id+"/"+c.n, name=c.label||c.known||"Sound "+(c.n+1), card=el("div","sound"+(c.changed?" yours":"")); cards.push([c,card]); grid.append(card);
    const wave=el("div","wave"), cv=el("canvas"), line=el("i"), play=el("button","play","\u25b6"); line.hidden=true; wave.append(cv,line);
    wave.onclick=soundPicture(cv,line,play,name,()=>soundWave(url)); waits.push([cv,url,c.changed?"#f0a050":"#7f93a8"]);
    const label=el("input"); label.value=c.label; label.maxLength=40; label.placeholder=c.known||"Sound "+(c.n+1)+": what is it?"; label.setAttribute("aria-label","Name of sound "+(c.n+1)); label.onchange=()=>soundSend({...at,label:label.value},"Saved.");
    const top=el("div","soundtop"); top.append(play,label); card.append(top,wave,el("small","",c.seconds+" s"+(c.changed?" \u00b7 yours: "+c.from:"")));
    const take=async(bytes,from)=>{try{say("Reading "+from+"..."); const data=await soundDecoded(bytes,c.rate), was=await soundWave(url+"?original"), [a,b]=soundEnds(data), end=Math.min(b,a+60*c.rate), loud=soundLoud(data,a,end);
        soundPut={n:c.n,from,data,rate:c.rate,start:a,end,gain:loud?Math.min(8,Math.max(.05,soundLoud(was.data)/loud)):1}; soundPut.match=soundPut.gain; say(""); draw(); document.querySelector(".cutter")?.scrollIntoView({block:"nearest"})}
      catch(e){say("Not done: "+(e.name==="EncodingError"?from+" is not a sound this browser can read":e.message))}};
    const pick=el("input"); pick.type="file"; pick.accept=".wav,.ogg,.mp3,.flac"; pick.hidden=true; pick.onchange=async()=>{const f=pick.files[0]; if(f) await take(await f.arrayBuffer(),f.name); pick.value=""};
    const acts=el("div","soundacts"), choose=el("button","","Replace..."), down=el("a","btn","Export"); choose.onclick=()=>pick.click(); down.href=url; down.download=bank.id+"_"+(c.n+1)+(c.label?"_"+c.label.replace(/[^A-Za-z0-9]+/g,"_"):"")+".wav";
    acts.append(choose,pick,libPick.select("song","From library...",async n=>take(await (await fetch("/api/library-file/"+encodeURIComponent(n))).arrayBuffer(),n)),down);
    if(c.changed){const old=el("button","","Hear the game's"), back=el("button","","Use the game's"); old.onclick=()=>soundWave(url+"?original").then(w=>Clip.play(w.data,w.rate,1,()=>{},()=>{})).catch(e=>say(e.message)); back.onclick=()=>soundSend({...at,reset:true},"The game's sound is back."); acts.append(old,back)}
    for(const f of ["dragover","dragleave","drop"]) card.addEventListener(f,e=>{e.preventDefault(); card.classList.toggle("over",f==="dragover"); const file=f==="drop"&&e.dataTransfer.files[0]; if(file) file.arrayBuffer().then(b=>take(b,file.name))});
    card.append(acts); if(soundPut&&soundPut.n===c.n) card.append(soundCutter(at,name))}
  sift();
  (async()=>{for(const [cv,url,colour] of waits){if(!cv.isConnected) return; try{const w=await soundWave(url); if(cv.isConnected) soundDraw(cv,w.data,colour)}catch(e){}}})();
  if(bank.clips.some(c=>c.changed)){const all=el("button","","Put back the whole set"); all.style.marginTop="14px"; main.append(all);
    all.onclick=()=>{if(confirm("Put all of the game's sounds back in "+bank.label+"? Your replacements in this set are removed.")) soundSend({bank:bank.id,reset:true},"The game's sounds are back.")}}}

// Your sound before it goes in: its two ends dragged on the wave, and how loud.
function soundCutter(at,name){
  const p=soundPut, box=el("div","cutter"), wave=el("div","wave tall"), cv=el("canvas"), line=el("i"), a=el("b","end"), b=el("b","end"), info=el("small"); line.hidden=true; wave.append(cv,line,a,b);
  const paint=()=>{if(cv.isConnected) soundDraw(cv,p.data,"#f0a050",p.start,p.end,p.gain); a.style.left=p.start/p.data.length*100+"%"; b.style.left=p.end/p.data.length*100+"%"; info.textContent=((p.end-p.start)/p.rate).toFixed(2)+" s of "+(p.data.length/p.rate).toFixed(2)+" s";
    a.setAttribute("aria-valuenow",(p.start/p.rate).toFixed(2)); b.setAttribute("aria-valuenow",(p.end/p.rate).toFixed(2))};
  const least=Math.min(p.data.length,Math.round(p.rate*.02)), move=(key,v)=>{v=Math.round(v); if(key==="start") p.start=Math.max(0,p.end-60*p.rate,Math.min(p.end-least,v)); else p.end=Math.min(p.data.length,p.start+60*p.rate,Math.max(p.start+least,v)); paint()};
  for(const [e,key,label] of [[a,"start","Start"],[b,"end","End"]]){e.tabIndex=0; e.setAttribute("role","slider"); e.setAttribute("aria-label",label); e.setAttribute("aria-valuemin",0); e.setAttribute("aria-valuemax",(p.data.length/p.rate).toFixed(2)); let held=false;
    e.onpointerdown=v=>{v.preventDefault(); e.focus(); e.setPointerCapture(v.pointerId); held=true}; e.onpointerup=e.onpointercancel=()=>held=false;
    e.onpointermove=v=>{if(held){const r=cv.getBoundingClientRect(); move(key,(v.clientX-r.left)/r.width*p.data.length)}};
    e.onkeydown=v=>{const n={ArrowLeft:-1,ArrowRight:1}[v.key]; if(n){v.preventDefault(); move(key,p[key]+n*p.rate*(v.shiftKey?.1:.01))}}}
  const cut=()=>p.data.subarray(p.start,p.end), play=el("button","play","\u25b6"), go=soundPicture(cv,line,play,"your sound",async()=>({data:cut(),rate:p.rate,gain:p.gain}));
  line.style.marginLeft="0"; cv.onclick=go;
  const loud=el("label","slide"), r=el("input"), o=el("output"); r.type="range"; r.min=-24; r.max=18; r.step=.5; r.value=20*Math.log10(p.gain); const show=()=>o.textContent=Math.round(p.gain*100)+"%"; r.oninput=()=>{p.gain=Math.pow(10,r.value/20); show(); paint()}; show(); loud.append(el("span","","How loud"),r,o);
  const match=el("button","","As loud as the game's"); match.onclick=()=>{p.gain=p.match; r.value=20*Math.log10(p.gain); show(); paint()};
  const put=el("button","primary","Put it in"), no=el("button","","Cancel"), row=el("div","row"), head=el("div","soundtop"); head.append(play,el("b","",p.from),info); row.append(put,no,match);
  put.onclick=async()=>{put.disabled=true; const d=cut(), pcm=new Uint8Array(d.length*2), v=new DataView(pcm.buffer), soft=Math.min(d.length>>1,Math.round(p.rate*.003)); // 3 ms in and out: no click where it was cut
    for(let i=0;i<d.length;i++){const k=Math.min(1,(p.start?(i+1)/soft:1),(p.end<p.data.length?(d.length-i)/soft:1)); v.setInt16(i*2,Math.round(Math.max(-1,Math.min(1,d[i]*p.gain*k))*32767),true)}
    let text=""; for(let i=0;i<pcm.length;i+=8192) text+=String.fromCharCode.apply(null,pcm.subarray(i,i+8192)); soundPut=null; await soundSend({...at,from:p.from,pcm:btoa(text)},name+" is yours now. Start the game to hear it.")};
  no.onclick=()=>{soundPut=null; draw()}; box.append(head,wave,loud,row); requestAnimationFrame(paint); return box}
