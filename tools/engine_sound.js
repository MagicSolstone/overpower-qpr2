// The engine made of dials, for the Studio's preview: src/decomp/engine_sound.c in JavaScript, line for line, so that
// what is heard here is what the game plays. tools/engine_sound_test.c prints the game's samples, to
// compare. The same file is the audio
// thread's (as an AudioWorklet) and the page's.
const ENGINE_DIALS=[["volume",100,0,200,.01],["recorded",0,0,100,.01],["firing",80,0,100,.01],["lumpy",20,0,100,.01],["growl",50,0,100,.01],
  ["rasp",30,0,100,.01],["knock",0,0,100,.01],["whine",0,0,100,.01],["air",15,0,100,.01],["pops",15,0,100,.01],["cylinders",1,1,12,1],
  ["strokes",4,2,4,1],["idle",1400,200,6000,1],["top",9000,1000,24000,1]];
class EngineSynth{
  constructor(){this.begin()}
  begin(){Object.assign(this,{noiseState:0x9E3779B9,revs:0,load:0,cycle:0,pulse:0,clatter:0,bang:0,lean:new Array(12).fill(0),whine:[0,0,0],
    low:[0,0],body:[0,0],tick:[0,0],hiss:[0,0],boom:0,dc:0,edge:0,next:0,begun:false})}
  noise(){let n=this.noiseState; n^=n<<13; n>>>=0; n^=n>>>17; n^=n<<5; this.noiseState=n>>>0; return this.noiseState/2147483648-1}
  static band(s,x,f,damp){s[0]+=f*s[1]; const high=x-s[0]-damp*s[1]; s[1]+=f*high; return s[1]}
  static tuned(hz){return 2*Math.sin(Math.PI*hz/48000)}
  render(d,revs,load,out){
    const RATE=48000, TURN=6.283185307179586, {band,tuned}=EngineSynth, lowF=tuned(150-85*d.growl), bodyF=tuned(300+260*d.rasp), tickF=tuned(2300), perCycle=d.strokes/2;
    revs=Math.min(1,Math.max(0,revs)); load=Math.min(1,Math.max(0,load));
    if(!this.begun){this.begun=true; this.revs=revs; this.load=load}
    for(let i=0;i<out.length;i++){
      this.revs+=(revs-this.revs)*.0006; this.load+=(load-this.load)*.0010;
      const turns=(d.idle+(d.top-d.idle)*this.revs)/60, fires=turns*d.cylinders/perCycle;
      this.cycle+=turns/perCycle/RATE;
      if(this.cycle*d.cylinders>=this.next+this.lean[this.next]){
        const strength=(.55+.45*this.load)*(1-.6*d.lumpy*(.5+.5*this.noise()));
        this.pulse+=strength; this.clatter=strength;
        if(this.load<.2&&this.revs>.3&&this.noise()>1-.10*d.pops) this.bang=.7+.3*this.noise();
        this.lean[this.next]=d.lumpy*((this.next&1?.35:0)+.06*(1+this.noise()));
        if(++this.next>=d.cylinders) this.next=0}
      if(this.cycle>=1){this.cycle-=1; this.next=0}
      const wide=this.noise();
      this.pulse*=1-(fires>90?fires*2.8:250)/RATE; this.clatter*=1-420/RATE; this.bang*=1-60/RATE;
      const x=this.pulse*(1+.35*wide)*Math.sqrt(1+fires/100);
      let y=d.firing*(band(this.low,x,lowF,.35)*(.5+1.9*d.growl)+band(this.body,x,bodyF,.8)*.9+x*.15);
      if(d.rasp>0){const torn=Math.tanh(y*(2+9*d.rasp)*(.5+.5*this.load)); this.edge+=(torn-this.edge)*.10; y+=d.rasp*.55*(torn-this.edge)*d.firing}
      y+=d.knock*2.2*(1-.5*this.revs)*band(this.tick,wide*this.clatter,tickF,.35);
      this.boom+=(wide*this.bang-this.boom)*.09; y+=d.pops*5*this.boom;
      if(d.whine>0){let sing=0; const ratio=[6,12.07,23.9], part=[1,.45,.22];
        for(let k=0;k<3;k++){const hz=turns*ratio[k]; this.whine[k]+=hz/RATE; this.whine[k]-=Math.floor(this.whine[k]); if(hz<9000) sing+=part[k]*Math.sin(TURN*this.whine[k])}
        y+=d.whine*.42*(.06+.94*this.revs)*(.35+.65*this.load)*sing}
      y+=d.air*.55*(.1+.9*this.revs)*(.25+.75*this.load)*band(this.hiss,wide,tuned(900+2600*this.revs),.9);
      this.dc+=(y-this.dc)*.003; y=(y-this.dc)*d.level;
      out[i]=80000*Math.tanh(y/80000)}}
  // the dials as the page keeps them (percent) to what the sound is made with
  static prepare(sent){
    const d={}; for(const [key,usual,low,high,unit] of ENGINE_DIALS) d[key]=Math.min(high,Math.max(low,Number(sent[key]??usual)))*unit;
    d.cylinders=Math.floor(d.cylinders+.5); d.strokes=d.strokes<3?2:4; if(d.top<d.idle*1.2) d.top=d.idle*1.2; d.level=10;
    let sum=0,heard=0,n=0; const out=new Float32Array(256), keep=Math.exp(-6.283185307179586*158.5/48000);
    for(const revs of [.08,.35,.8]){const s=new EngineSynth(); let high=0,before=0;
      for(let k=0;k<40;k++){s.render(d,revs,.8,out); for(const v of out){high=keep*(high+v-before); before=v; if(k>=8){sum+=v*v; heard+=high*high; n++}}}}
    sum=Math.sqrt(Math.sqrt(sum/n)*Math.sqrt(heard/n)); d.level=sum>.01?Math.min(200000,10*13000/sum):0; return d}
}
if(typeof registerProcessor==="function") registerProcessor("engine",class extends AudioWorkletProcessor{
  constructor(){super(); this.synth=new EngineSynth(); this.d=null; this.revs=0; this.load=0;
    this.port.onmessage=e=>{const m=e.data; if(m.dials) this.d=EngineSynth.prepare(m.dials); if(m.revs!==undefined){this.revs=m.revs; this.load=m.load}}}
  process(_,outputs){const out=outputs[0][0]; if(this.d){this.synth.render(this.d,this.revs,this.load,out); for(let i=0;i<out.length;i++) out[i]=Math.tanh(out[i]*this.d.volume/70000)} return true}
});
if(typeof module!=="undefined") module.exports={EngineSynth,ENGINE_DIALS};
