export const training = {title:'Pulse training',id:'metro',duration:60,bpm:120,offset:0,
  beats:Array.from({length:120},(_,i)=>i/2)}

export function songTitle(name) {
  return name.replace(/\.[^.]*$/,'')
    .replace(/^YTSave\.to_YouTube_Media_.{11}_/i,'')
    .replace(/_\d+_\d+k$/i,'').replace(/[-_]+/g,' ').replace(/\s+(lyrics?|official (music )?(audio|video))$/i,'')
    .replace(/\s+/g,' ').trim() || 'Untitled'
}

export async function library(){
  try {
    const response=await fetch('./__tracks/')
    if (!response.ok || !response.headers.get('content-type')?.includes('json')) return []
    return (await response.json()).map(({name,size,mtimeMs})=>({
      title:songTitle(name),url:'./__tracks/'+encodeURIComponent(name),id:name+':'+size+':'+mtimeMs
    }))
  } catch { return [] }
}

export function clockString(sec){
  const s = Math.max(0,Math.round(sec))
  return Math.floor(s/60)+':'+String(s%60).padStart(2,'0')
}

export async function loadTrack(track){
  if(track===training)return track
  const bytes = track.file ? await track.file.arrayBuffer() : await (await fetch(track.url)).arrayBuffer()
  // A single in-memory track keeps the play clock and tempo map on exactly
  // the same decoded samples, even when the source is a compressed file.
  const decoder = new OfflineAudioContext(2,1,44100)
  let audio
  try {
    audio = await decoder.decodeAudioData(bytes)
  } catch(error) {
    if(!track.url)throw error
    const mp3=await fetch(track.url+'?compat')
    audio=await decoder.decodeAudioData(await mp3.arrayBuffer())
  }
  if (audio.duration<5) throw new Error('Choose a track at least five seconds long.')
  return {...track,audio,duration:audio.duration,...await findBeats(audio)}
}

function findBeats(audio){
  const channels=Array.from({length:Math.min(2,audio.numberOfChannels)},(_,c)=>audio.getChannelData(c).slice())
  const {duration,length,sampleRate}=audio
  return new Promise((resolve,reject)=>{
    const worker=new Worker(new URL('./tempo-worker.js',import.meta.url),{type:'module'})
    const finish=(done,value)=>{worker.terminate();done(value)}
    worker.onmessage=e=>finish(resolve,e.data)
    worker.onerror=e=>finish(reject,new Error(e.message||'Beat analysis failed'))
    worker.postMessage({channels,duration,length,sampleRate},channels.map(c=>c.buffer))
  })
}

export class Player {
  constructor(){
    this.position=0
    this.volume=.78
    this.effects=.55
  }
  async unlock(){
    if(!this.ctx){
      this.ctx = new AudioContext({latencyHint:'interactive'})
      this.out = this.ctx.createGain()
      this.out.connect(this.ctx.destination)
      this.out.gain.value=this.volume
      // Short noise impulses for cut feedback and the silent practice timer.
      this.noise = this.ctx.createBuffer(1,Math.ceil(this.ctx.sampleRate*.09),this.ctx.sampleRate)
      const samples = this.noise.getChannelData(0)
      for(let i=0;i<samples.length;i++) samples[i]=(Math.random()*2-1)*(1-i/samples.length)**3
    }
    await this.ctx.resume()
  }
  setVolume(value){
    this.volume=value
    if(this.out)this.out.gain.setTargetAtTime(value,this.ctx.currentTime,.015)
  }
  get time(){
    return this.running ? this.ctx.currentTime-this.origin : this.position
  }
  start(track,position=0){
    this.stop()
    this.track=track
    this.position=position
    this.origin=this.ctx.currentTime-position+.085
    this.running=true
    if(track.audio){
      this.source=this.ctx.createBufferSource()
      this.source.buffer=track.audio
      this.source.connect(this.out)
      this.source.start(this.origin+position,position)
    }else{
      this.tick=Math.ceil(position*2)
      this.ticks=[]
    }
  }
  update(){
    if(this.running&&!this.track.audio) {
      while(this.tick/2 < Math.min(this.track.duration,this.time+.15)) {
        this.ticks.push(this.sound(2400,this.tick%4?.27:.55,this.origin+this.tick/2))
        this.tick++
      }
    }
  }
  stop(){
    if(!this.running)return
    this.position=Math.max(0,this.time)
    this.running=false
    this.source?.stop()
    this.source=null
    this.ticks?.forEach(n=>n.stop())
    this.ticks=null
    this.track=null
  }
  sound(freq,level,time=this.ctx.currentTime){
    const src = this.ctx.createBufferSource(), gain=this.ctx.createGain(),filter=this.ctx.createBiquadFilter()
    src.buffer=this.noise
    filter.type='bandpass'
    filter.frequency.value=freq
    filter.Q.value=.85
    gain.gain.value=level
    src.connect(filter).connect(gain).connect(this.out)
    src.start(time)
    return src
  }
  cut(){
    this.sound(510,.89*this.effects)
    this.sound(5100,.39*this.effects)
  }
}
