// Smoke-test the WebXR lifecycle and controller/scene wiring in a test-only
// browser context. This does not measure headset performance or comfort.
import { chromium } from 'playwright-core'
import assert from 'node:assert/strict'
import { mkdir } from 'node:fs/promises'

const browser=await chromium.launch({channel:process.env.BROWSER_CHANNEL||'chrome',
  args:['--enable-unsafe-swiftshader','--mute-audio']})
try{
  await mkdir('artifacts',{recursive:true})
  const page=await browser.newPage({viewport:{width:1000,height:500}})
  const errors=[]
  page.on('pageerror',e=>{console.error(e);errors.push(e)})
  page.on('console',msg=>{if(msg.type()==='error'){console.error(msg.text());errors.push(msg.text())}})
  await page.addInitScript(()=>{
    const v=window.testVR={t:0,words:[],frames:0,pulses:0}
    const draw=CanvasRenderingContext2D.prototype.fillText
    CanvasRenderingContext2D.prototype.fillText=function(...args){
      v.words.push(String(args[0]))
      return draw.apply(this,args)
    }
    window.AudioContext=class extends AudioContext{get currentTime(){return v.t}}
    Object.defineProperty(WebGL2RenderingContext.prototype,'makeXRCompatible',{value:async()=>{}})
    delete window.XRWebGLBinding
    Object.defineProperty(window,'XRWebGLLayer',{value:class{
      framebuffer=null
      framebufferWidth=1000
      framebufferHeight=500
      getViewport(view){return {x:view.eye==='left'?0:500,y:0,width:500,height:500}}
    }})
    const sources=['left','right'].map((handedness,i)=>({
      handedness,gripSpace:{x:i?.26:-.26},targetRaySpace:{},
      gamepad:{buttons:Array.from({length:6},()=>({pressed:false})),hapticActuators:[{pulse(){v.pulses++}}]},
    }))
    const transform=(x=0,y=0,z=0)=>({position:{x,y,z},orientation:{x:0,y:0,z:0,w:1},
      matrix:new Float32Array([1,0,0,0,0,1,0,0,0,0,1,0,x,y,z,1])})
    const views=sources.map(s=>({eye:s.handedness,transform:transform(s.handedness==='left'?-.032:.032),
      projectionMatrix:new Float32Array([1,0,0,0,0,1,0,0,0,0,-1.00046,-1,0,0,-.070016,0])}))
    const session=v.session=new EventTarget()
    const frame={session,getViewerPose:()=>({views,transform:transform()}),
      getPose:space=>({transform:transform(space.x,-.615,-.28)})}
    v.trigger=()=>session.dispatchEvent(Object.assign(new Event('selectstart'),{frame,inputSource:sources[0]}))
    Object.assign(session,{inputSources:sources,visibilityState:'visible',
      requestAnimationFrame:cb=>requestAnimationFrame(t=>{if(!v.ended){cb(t,frame);v.frames++}}),
      cancelAnimationFrame:id=>cancelAnimationFrame(id),
      requestReferenceSpace:async()=>new EventTarget(),updateRenderState:()=>{},
      end:async()=>{v.ended=true;await Promise.resolve();session.dispatchEvent(new Event('end'))}})
    Object.defineProperty(navigator,'xr',{value:{
      requestSession:async()=>session,isSessionSupported:async()=>true
    }})
  })
  await page.goto('http://127.0.0.1:5173/',{waitUntil:'networkidle'})
  await page.click('#track')
  await page.getByRole('button',{name:/Pulse training/}).click()
  await page.click('#play')
  const waitFor=word=>page.waitForFunction(w=>testVR.words.includes(w),word,{timeout:4500})
  await waitFor('Pull trigger to start')
  await page.screenshot({path:'artifacts/vr-ready.png'})
  await page.evaluate(()=>testVR.trigger())
  await waitFor('TIME LEFT')
  const move=(t,x)=>page.evaluate(async([time,pos])=>{
    const v=testVR
    v.t=time
    v.session.inputSources[0].gripSpace.x=pos
    await new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve())))
  },[t,x])
  await move(2.035,-.54)
  await page.screenshot({path:'artifacts/vr-play.png'})
  await move(2.115,.02)
  assert.equal(await page.evaluate(()=>testVR.pulses),1)
  await waitFor('100')
  const press=async(i,value)=>page.evaluate(([k,val])=>{
    testVR.session.inputSources[0].gamepad.buttons[k].pressed=val
  },[i,value])
  await press(4,true)
  await waitFor('PAUSED')
  await press(4,false)
  await page.evaluate(()=>testVR.trigger())
  await move(62,0)
  await waitFor('RESULTS')
  await press(5,true)
  await page.waitForSelector('#menu',{timeout:4500})
  assert.deepEqual(errors,[])
  console.log('Passed stereo session, controller trigger, 100-point swing, haptic, pause, resume, results and exit.')
}finally{await browser.close()}
