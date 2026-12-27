import './style.css'
import {icon} from './icons.js'
import {Scene} from './scene.js'
import {Game} from './game.js'
import {Player,clockString,library,loadTrack,songTitle,training} from './audio.js'

const $=id=>document.getElementById(id)
const text=(id,value)=>{if($(id).textContent!==String(value)) $(id).textContent=value}
const cap=word=>word[0].toUpperCase()+word.slice(1)
const player=new Player()
const options={difficulty:'normal',sabers:2,hand:'right',offsetMs:0,reduced:matchMedia('(prefers-reduced-motion: reduce)').matches}
const dialog=$('dialog')
let scene,game,track=training,mode='menu',xr=false,canXR=false,loading=false,request=0
let tracked=false,lastTracked=0,feedback='',feedbackUntil=0,beat=0,lastFrame=0
let muted=false,level=.78,toastTimer
const chosenFiles=[]

function read(key){
  try{return JSON.parse(localStorage.getItem('jigga:'+key))} catch {return null}
}
function save(key,value){
  try{localStorage.setItem('jigga:'+key,JSON.stringify(value))} catch { /* Private browsing. */ }
}
const prefs=read('prefs')
if(prefs){
  Object.assign(options,prefs.options)
  level=prefs.level
  player.effects=prefs.effects
}
function persist(){
  save('prefs',{options,level,effects:player.effects})
}
function toast(message){
  clearTimeout(toastTimer)
  $('toast').hidden=false
  text('toast',message)
  toastTimer=setTimeout(()=>$('toast').hidden=true,5500)
}
function volume(){
  player.setVolume(muted?0:level)
  const silent=muted||level===0
  $('volume').innerHTML=icon(silent?'mute':'volume')
  $('volume').title=silent?'Unmute':'Mute'
  $('volume').setAttribute('aria-label',$('volume').title)
}
function selected(){
  $('difficulty').querySelector('span').textContent=cap(options.difficulty)
  $('sabers').querySelector('span').textContent=options.sabers===2?'Dual sabers':cap(options.hand)+' solo'
  $('sabers').firstElementChild.innerHTML=icon(options.sabers===2?'dual':'solo')
  $('play').disabled=$('vr').disabled=loading||!scene
  $('play').querySelector('span').textContent=canXR?'Enter VR':'Play'
  $('play').querySelector('i').innerHTML=icon(canXR?'headset':'play')
  $('vr').querySelector('span').textContent=canXR?'Play on screen':'Enter VR'
  $('vr').querySelector('i').innerHTML=icon(canXR?'play':'headset')
  if(!loading){
    text('trackName',track.title)
    text('details',Number(track.bpm.toFixed(1))+' BPM   •   '+clockString(track.duration))
  }
  persist()
}
function show(title,body=''){
  text('title',title)
  $('content').innerHTML=body
  $('close').hidden=mode==='results'
  if(!dialog.open)dialog.showModal()
}
function choice(label,info,act,active=false,symbol=''){
  const b=document.createElement('button')
  b.className='choice'+(active?' active':'')
  const span=document.createElement('span')
  span.textContent=label
  if(info){
    const sub=document.createElement('small')
    sub.textContent=info
    span.append(sub)
  }
  b.append(span)
  if(active||symbol)b.insertAdjacentHTML('beforeend',icon(active?'check':symbol))
  b.onclick=()=>{dialog.close();act()}
  $('content').append(b)
}
function confirmButton(label,action){
  const b=document.createElement('button')
  b.className='primary'
  b.textContent=label
  b.onclick=()=>{dialog.close();action()}
  $('content').append(b)
}
function dismiss(){
  if(mode==='results')return
  dialog.close()
  if(mode==='paused')resume()
}
$('close').onclick=dismiss
dialog.oncancel=e=>{e.preventDefault();dismiss()}
dialog.onclick=e=>{if(e.target===dialog){
  const rect=dialog.getBoundingClientRect()
  if(e.clientX<rect.left||e.clientX>rect.right||e.clientY<rect.top||e.clientY>rect.bottom)dismiss()
}}

async function selectSong(song){
  const id=++request
  loading=true
  text('trackName',song.title)
  text('details','Finding the beat…')
  selected()
  try{
    const result=await loadTrack(song)
    if(request!==id)return
    track=result
    if(!song.file)save('song',song.id)
  }catch(error){
    if(request===id)toast(error.message.includes('five seconds')?error.message:'Couldn’t read that song. Try another track or a WAV or MP3 file.')
  }finally{
    if(request===id){loading=false;selected()}
  }
}
$('track').onclick=async()=>{
  show('Select track')
  const files=await library()
  if(!dialog.open||$('title').textContent!=='Select track')return
  for(const song of [...files,...chosenFiles,training]){
    choice(song.title,song===training?'60 seconds of practice clicks':song.file?'From this device':'Local library',
      ()=>selectSong(song),track.id===song.id,'wave')
  }
  choice('Open audio file','Analyze a song on this device',()=>$('file').click(),false,'add')
}
$('file').onchange=e=>{
  const file=e.target.files[0]
  if(!file)return
  const song={title:songTitle(file.name),file,id:[file.name,file.size,file.lastModified].join(':')}
  if(!chosenFiles.some(s=>s.id===song.id))chosenFiles.unshift(song)
  e.target.value=''
  selectSong(song)
}
$('difficulty').onclick=()=>{
  show('Difficulty')
  for (const [name,info] of [
    ['easy','Fewer cubes with short, comfortable reaches.'],
    ['normal','Alternating swings and occasional paired cuts.'],
    ['hard','Fast combinations and cuts between beats.'],
  ])choice(cap(name),info,()=>{options.difficulty=name;selected()},options.difficulty===name)
}
$('sabers').onclick=()=>{
  show('Sabers')
  for (const [key,label,info] of [
    ['dual','Dual sabers','Orange on the left, cyan on the right.'],
    ['left','Left solo','Use only your left controller.'],
    ['right','Right solo','Use only your right controller.'],
  ])choice(label,info,()=>{
    options.sabers=key==='dual'?2:1
    if(key!=='dual') options.hand=key
    selected()
  },options.sabers===2?key==='dual':options.hand===key)
}
$('help').onclick=()=>{
  show('How to play',`
    <p><strong>On Quest</strong> · Select Enter VR, face forward and pull a trigger. Swing a blade through each cube as it reaches the brackets. The orange blade cuts orange cubes and the cyan blade cuts cyan ones.</p>
    <p><strong>On screen</strong> · Swipe across cubes with the mouse or a finger on the beat. No click needed. The pointer selects a blade automatically.</p>
    <p><strong>Score</strong> · A perfect cut earns 100 points. Keep your streak for a multiplier up to 4×. A miss resets it.</p>
    <p>Press A or X to pause in VR, then B or Y to exit. Use Esc on screen.</p>`)
}
$('volume').onclick=()=>{
  if(!level){level=.78;muted=false}else muted=!muted
  volume();persist()
}
$('fullscreen').onclick=async()=>{
  try{if(document.fullscreenElement)await document.exitFullscreen()
  else await document.documentElement.requestFullscreen()}
  catch{toast('Full screen is unavailable in this window.')}
}
document.onfullscreenchange=()=>{
  $('fullscreen').title=document.fullscreenElement?'Exit full screen':'Full screen'
  $('fullscreen').setAttribute('aria-label',$('fullscreen').title)
}
$('settings').onclick=()=>{
  show('Settings',`
    <label>Master volume <output id="levelLabel"></output><input type="range" id="level" aria-label="Master volume"></label>
    <label>Cut effects <output id="effectsLabel"></output><input type="range" id="effects" aria-label="Cut effects"></label>
    <label>Beat delay <output id="delayLabel"></output><input type="range" min="-250" max="250" step="5" id="delay" aria-label="Beat delay"></label>
    <p>Increase the delay if cubes arrive before you hear the beat.</p>
    <label>Reduce motion <input type="checkbox" id="reduced"></label>`)
  for(const [key,value,fn] of [
    ['level',muted?0:level*100,n=>{level=n/100;muted=false;volume()}],
    ['effects',player.effects*100,n=>player.effects=n/100],
    ['delay',options.offsetMs,n=>options.offsetMs=n]
  ]) {
    const input=$(key)
    input.value=value
    const label=()=>text(key+'Label',input.value+(key==='delay'?' ms':'%'))
    label()
    input.oninput=()=>{fn(+input.value);label();persist()}
  }
  $('reduced').checked=options.reduced
  $('reduced').onchange=e=>{options.reduced=e.target.checked;persist()}
}

function home(){
  player.stop()
  mode='menu'
  game=null
  xr=false
  tracked=false
  scene.transition(true,false)
  $('menu').hidden=false
  $('hud').hidden=true
  selected()
}
function start(){
  game=new Game({...options,chords:xr,beats:track.beats,swing:track.swing,bpm:track.bpm,duration:track.duration})
  feedback=''
  beat=0
  mode='playing'
  if(!xr) {
    scene.transition(false,false)
    $('menu').hidden=true
    $('hud').hidden=false
  }
  player.start(track)
}
async function desktop(){
  await player.unlock()
  start()
}
function pause(){
  if(mode!=='playing')return
  player.stop()
  mode='paused'
  game.clearBlades()
  if(xr)return
  show('Paused','<p id="pausedSong"></p>')
  text('pausedSong',track.title+' · '+clockString(player.time)+' / '+clockString(track.duration))
  choice('Restart track','',start)
  choice('Main menu','',home)
  confirmButton('Resume',resume)
}
async function resume(){
  if(mode!=='paused')return
  await player.unlock()
  mode='playing'
  player.start(track,player.position)
}
function results(){
  mode='results'
  player.stop()
  const key=['best',track.id,options.difficulty,options.sabers,xr].join(':')
  const best=Math.max(game.score,read(key)||0)
  save(key,best)
  if (xr)return
  const r=game.results()
  show('Track complete',`
    <div class="total">${r.score.toLocaleString()} pts</div>
    <p>Best score &nbsp; <strong>${best.toLocaleString()}</strong> · ${cap(options.difficulty)}</p>
    <p><strong>${r.hits} / ${r.total}</strong> cubes cut · <strong>${r.accuracy}%</strong> hit rate</p>
    <p>Best combo &nbsp; <strong>${r.maxCombo}</strong></p>
    <p>${r.perfect} perfect · ${r.great} great · ${r.good} good</p>`)
  choice('Main menu','',home)
  confirmButton('Play again',start)
}
$('pause').onclick=pause
window.addEventListener('keydown',e=>{
  if(dialog.open||xr||e.repeat)return
  if((e.code==='Escape'||e.code==='Space')&&mode==='playing'){e.preventDefault();pause()}
})
document.addEventListener('visibilitychange',()=>{if(document.hidden&&!xr)pause()})
window.addEventListener('blur',()=>{if(!xr)pause()})

async function enterVR(){
  if(!canXR){
    show('Play on Quest',`
      <p>Open this game in <strong>Quest Browser</strong> using HTTPS or the USB launcher.</p>
      <p>For USB, connect your Quest, allow USB debugging and run <strong>npm run quest</strong> on the PC. Open <strong>http://localhost:5173/</strong> in the headset.</p>
      <p>Clear room to swing, secure your wrist straps and keep the cable out of your reach.</p>`)
    confirmButton('Play on screen',desktop)
    return
  }
  let session
  try{
    const audioReady=player.unlock()
    session=await navigator.xr.requestSession('immersive-vr',{optionalFeatures:['local-floor']})
    await audioReady
    xr=true
    mode='ready'
    tracked=false
    $('menu').hidden=true
    scene.transition(false,true)
    session.addEventListener('selectstart',()=>{
      if(!tracked||session.visibilityState!=='visible')return
      if(mode==='ready'||mode==='results')start()
      else if(mode==='paused')resume()
    })
    session.addEventListener('visibilitychange',()=>{if(session.visibilityState!=='visible')pause()})
    await scene.renderer.xr.setSession(session)
    scene.renderer.xr.getReferenceSpace().addEventListener('reset',()=>{
      scene.centered=false
      pause()
    })
  }catch(e){
    await session?.end().catch(()=>{})
    home()
    toast('Couldn’t enter VR. Check headset permissions and try again.')
    console.warn(e)
  }
}
$('play').onclick=()=>canXR?enterVR():desktop()
$('vr').onclick=()=>canXR?desktop():enterVR()

function tick(now,frame) {
  now*=.001
  const dt=Math.min(.1,Math.max(0,now-lastFrame))
  lastFrame=now
  if(xr&&!frame)return
  let blades=[]
  if(xr){
    const input=scene.readXR(frame,options)
    blades=input.blades
    tracked=input.tracked
    if(tracked)lastTracked=now
    if(input.pause||now-lastTracked>.75)pause()
    if(input.exit&&mode!=='playing') frame.session.end()
  }else if(mode==='playing')blades=scene.desktopBlades(options)
  const time=player.time-options.offsetMs*.001
  if(mode==='playing'){
    player.update()
    while(beat+1<track.beats.length&&track.beats[beat+1]<=time)beat++
    if(time>=feedbackUntil)feedback=''
    for(const event of game.update(time,blades)){
      const hit=event.type==='hit'
      feedback=hit?event.rating.toUpperCase()+'  +'+event.points:'MISS'
      feedbackUntil=time+.42
      if(hit){scene.slice(event,options.reduced);player.cut()}
    }
    if(!xr) {
      text('score',game.score.toLocaleString())
      text('combo',game.combo)
      text('mult',game.multiplier+'×')
      text('time',clockString(time)+' / '+clockString(track.duration))
      $('progress').style.transform='scaleX('+Math.max(0,time/track.duration)+')'
      text('hint',time<(game.notes[0]?.time??2)-.3?'Swipe through cubes on the beat':'')
      text('feedback',feedback)
      $('feedback').style.color=feedback==='MISS'?'#ff9765':''
    }
    if(game.finished&&player.time>=track.duration)results()
  }
  scene.render({now,dt,time,mode,game,track,beat,feedback,tracked,options})
}
async function boot(){
  volume()
  try{
    scene=new Scene($('world'))
    scene.transition(true,false)
    scene.renderer.xr.addEventListener('sessionend',home)
    scene.renderer.setAnimationLoop(tick)
  }catch(error){
    show('Graphics unavailable','<p>Open the game in Quest Browser or a browser with WebGL 2 enabled.</p>')
    throw error
  }
  navigator.xr?.isSessionSupported('immersive-vr').then(available=>{canXR=available;selected()}).catch(()=>{})
  const files=await library()
  const recent=read('song')
  await selectSong([...files,training].find(s=>s.id===recent)||files[0]||training)
}
boot()
