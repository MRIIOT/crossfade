// Synthetic full-band songs whose exact beat times are known.
const SR=22050
export function rng(seed){return()=>{seed=seed+0x6D2B79F5|0;let t=Math.imul(seed^seed>>>15,1|seed);t=t+Math.imul(t^t>>>7,61|t)^t;return((t^t>>>14)>>>0)/4294967296}}
export function song(o){
  const {bpm=120,offset=.37,duration=90,seed=1,swing=.5,jitter=0,meter=4,tempo,pattern,gain=1,vocals=.12,sections=()=>1,beatAt}=o
  const r=rng(seed), n=Math.round(duration*SR), x=new Float32Array(n)
  const beats=[];let t=offset
  if(beatAt) for(let i=0;(t=beatAt(i))<duration;i++)beats.push(t)
  else for(let i=0;t<duration;i++){beats.push(t);t+=60/(tempo?tempo(t):bpm)}
  const N=()=>r()*2-1
  const add=(time,len,f)=>{const s=Math.round(time*SR);for(let i=Math.max(0,-s);i<len*SR&&s+i<n;i++)x[s+i]+=f(i/SR)}
  const voices={
    K:(t,v)=>{add(t,.25,u=>v*.9*Math.sin(2*Math.PI*(50*u+ 4*(1-Math.exp(-u*35))))*Math.exp(-u*14))},
    S:(t,v)=>add(t,.2,u=>v*(.45*N()*Math.exp(-u*22)+.3*Math.sin(2*Math.PI*190*u)*Math.exp(-u*25))),
    H:(t,v)=>{let p=0;add(t,.06,u=>{const a=N(),h=a-p;p=a;return v*.16*h*Math.exp(-u*70)})},
    O:(t,v)=>{let p=0;add(t,.25,u=>{const a=N(),h=a-p;p=a;return v*.22*h*Math.exp(-u*12)})},
    B:(t,v)=>{const f=[55,65.4,49,73.4][Math.floor(r()*4)];add(t,.3,u=>v*.4*Math.min(1,u*150)*Math.sin(2*Math.PI*f*u)*Math.exp(-u*5))},
    C:(t,v)=>{const f=220*2**(Math.floor(r()*5)/12);add(t,.4,u=>v*.12*Math.min(1,u*100)*[1,1.26,1.5].reduce((a,m)=>a+Math.sin(2*Math.PI*f*m*u)+.4*Math.sin(4*Math.PI*f*m*u),0)*Math.exp(-u*6))},
    P:(t,v)=>{const f=196*2**(Math.floor(r()*8)/12);add(t,1.2,u=>v*.2*Math.min(1,u*40)*[1,1.25,1.5].reduce((a,m)=>a+Math.sin(2*Math.PI*f*m*u),0)*Math.exp(-u*2.5))},
  }
  // pattern: {voice:'16th string over one bar(s)'}; positions divide each beat by `div`.
  const div=o.div??4
  for(const [v,str] of Object.entries(pattern)){
    for(let i=0;i<beats.length*div;i++){
      const c=str[i%str.length]; if(!c||c==='.')continue
      const b=Math.floor(i/div), s=(i%div)/div, len=(beats[b+1]??beats[b]+60/bpm)-beats[b]
      let frac=s
      if(swing!==.5) frac=s<.5?s*2*swing:swing+(s-.5)*2*(1-swing)
      const time=beats[b]+frac*len+(jitter?N()*jitter:0)
      const level=sections(time/duration,v)
      if(level) voices[v[0]](time,level*(c==='x'?1:c==='o'?.5:1.4)*(.9+.2*r()))
    }
  }
  // Sustained pad and unsynchronized vocal-like syllables.
  for(let i=0;i<n;i++)x[i]+=.03*Math.sin(2*Math.PI*146.8*i/SR)+.03*Math.sin(2*Math.PI*220*i/SR)+.004*N()
  if(vocals)for(let t=1;t<duration-1;t+=.15+.5*r()){const f=180+200*r();add(t,.3,u=>vocals*Math.sin(Math.PI*u/.3)*(Math.sin(2*Math.PI*f*u)+.5*Math.sin(4*Math.PI*f*u)+.3*Math.sin(6*Math.PI*f*u)))}
  for(let i=0;i<n;i++)x[i]=gain*Math.tanh(x[i])
  return {beats,swing,audio:{duration,length:n,sampleRate:SR,numberOfChannels:1,getChannelData:()=>x}}
}
const house={K:'x...',O:'..x.',S:'....x...',H:'x.x.',B:'..x.'}
const rock={K:'x.......x.x.....',S:'....x.......x...',H:'x.x.',B:'x.x.',C:'x.......x.......'}
export const cases={
  'house 124':{bpm:124,pattern:house},
  'techno 138, offbeat bass':{bpm:138,pattern:{K:'x...',O:'..X.',B:'.xxx'}},
  'rock 118':{bpm:118,pattern:rock},
  'pop punk 155':{bpm:155,pattern:{...rock,K:'x..x..x.x..x..x.'}},
  'trap 140 half-time':{bpm:140,pattern:{K:'x.....x...x.....',S:'........x.......',H:'x.x.x.x.x.xxx.x.',B:'x.....x...x.....'}},
  'trap 146 hat rolls':{bpm:146,pattern:{K:'x.....x.......x...x...x.........',S:'........x.......',H:'x.x.x.xxx.x.xxxx',B:'x.....x.......x.'}},
  'drum & bass 174':{bpm:174,pattern:{K:'x.........x.....',S:'....x.......x...',H:'x.x.',B:'x.....x...x.....'}},
  'boom-bap 90 swung':{bpm:90,swing:.5,pattern:{K:'x.....x.x.x.....',S:'....x.......x...',H:'x.x.',B:'x.....x...x.....'}},
  'shuffle 120':{bpm:120,swing:.667,pattern:{K:'x.......x.......',S:'....x.......x...',H:'x.x.',B:'x.x.',C:'..x.'}},
  'swing jazz 150':{bpm:150,swing:.64,pattern:{O:'x...x.x.',B:'x...',C:'..x.......x.....',H:'....x...'}},
  'reggae 76 one-drop':{bpm:76,pattern:{K:'........x.......',S:'........x.......',H:'x.x.',C:'..X.',B:'....x.x.x...x...'}},
  'ska 150 offbeats':{bpm:150,pattern:{K:'x.......x.......',S:'....x.......x...',C:'..X.',H:'..x.',B:'x...'}},
  'dembow 96':{bpm:96,pattern:{K:'x...',S:'...x..x.',H:'x.x.',B:'x.....x.'}},
  'funk 108 syncopated':{bpm:108,pattern:{K:'x.x....x..x.....',S:'....x..o.o..x..o',H:'xxxx',B:'x..x..x...xx..x.'}},
  'waltz 100':{bpm:100,pattern:{K:'x...........',S:'....x...x...',P:'x...........',C:'....x...x...'}},
  '6/8 ballad 66':{bpm:66,div:3,pattern:{K:'x.....',S:'...x..',H:'xxx',P:'x.....'}},
  '7/8 rock':{bpm:130,div:4,pattern:{K:'x.....x.......'.replace(/$/,''),S:'....x.....x...',H:'x.'}},
  'piano ballad 64':{bpm:64,vocals:.08,pattern:{P:'x.o.o.o.'}},
  'soft piano 92':{bpm:92,vocals:.05,pattern:{P:'x...o...'}},
  'metal 200 double kick':{bpm:200,pattern:{K:'xxxx',S:'....x...',O:'x...',C:'x.......x..x..x.'}},
  'blast 220':{bpm:220,pattern:{K:'x.x.',S:'.x.x'.replace('.x.x','..x.'),O:'x...'}},
  'live drummer ±3% drift':{bpm:112,jitter:.01,tempo:t=>112*(1+.03*Math.sin(t/9)),pattern:rock},
  'drumless 25s intro':{bpm:126,pattern:{...house,P:'x...............'},sections:(p,v)=>v==='P'?1:p>.28?1:0},
  'long breakdown':{bpm:128,duration:150,pattern:{...house,P:'x.......x.....x.'},sections:(p,v)=>v==='P'?.7:p>.4&&p<.65?0:1},
  'tempo change 100→140':{tempo:t=>t<45?100:140,pattern:rock},
  'edit skips half beat':{beatAt:i=>.3+i*.5+(i>90?.25:0),bpm:120,duration:90,pattern:house},
  'edit skips 0.17s':{beatAt:i=>.3+i*.5+(i>90?.17:0),bpm:120,duration:90,pattern:rock},
  'quiet master':{bpm:105,gain:.02,pattern:rock},
  'loud vocals':{bpm:98,vocals:.45,pattern:rock},
  'triplet trap 150':{bpm:75,div:6,pattern:{K:'x.....x.x...',S:'......x.....',H:'x.xxx.',B:'x.......x...'}},
  'triplet hats pop 150':{bpm:150,pattern:{K:'x.....x.......x.',S:'........x.......',H:'x.x.',C:'x.....x.....x...'}},
  'dotted synth 120':{bpm:120,pattern:{K:'x.......x.......',S:'....x.......x...',C:'x..x..x..x..x...'}},
  'tresillo pop 100':{bpm:100,pattern:{K:'x..x..x.',S:'....x...',C:'x..x..x.',H:'x.x.'}},
  'phonk 130 cowbell':{bpm:130,pattern:{K:'x..x..x...x..x..',S:'....x.......x...',C:'x.xx.xx.x.xx.x..',H:'..x.'}},
  'garage 132 swung':{bpm:132,swing:.6,pattern:{K:'x.........x.....',S:'....x.......x...',H:'..x.',B:'x..x..x...x..x..'}},
  'rubato piano':{beatAt:i=>.4+i*.62+.12*Math.sin(i/3),bpm:97,vocals:.03,duration:90,pattern:{P:'x...',C:'x...'}},
  '8 second clip':{bpm:122,duration:8,pattern:rock},
  '7 minute song 127.3':{bpm:127.3,duration:420,pattern:house},
}
for(const b of [60,67,75,79,81,85,95,103,110,133,145,152,159,161,165,185])cases['rock sweep '+b]={bpm:b,pattern:rock,seed:b}
for(const b of [82,117,130,158,163,170])cases['house sweep '+b]={bpm:b,pattern:house,seed:b}
