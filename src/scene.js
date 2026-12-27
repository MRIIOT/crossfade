import * as T from 'three'
import { arena } from './arena.js'
import { cube, Saber, Bursts } from './objects.js'
import { CUBE_SIZE,HIT_Z,LEAD } from './game.js'
import { VRHud } from './vr-hud.js'

const v3=(x,y,z)=>new T.Vector3(x,y,z)
const sides=['left','right']
const sign=hand=>hand==='left'?-1:1

// In the menu the same arena and equipment are framed as a moving title shot.
function makeTitle(stage) {
  const group = new T.Group()
  stage.add(group)
  const items=[
    ['left',-.215,.051,1.49,.183,.19,-.24,-.28],
    ['right',.246,.004,1.31,.202,-.16,.25,.23],
    ['right',.05,.063,3.22,.062,.22,.27,-.16],
    ['left',-.04,-.029,4.8,.053,-.25,-.25,.12],
    ['right',.022,-.014,7.5,.03,.14,.21,.12],
  ].map(([hand,x,y,depth,size,rx,ry,rz])=>{
    const mesh = cube(hand)
    group.add(mesh)
    return {mesh,x,y,depth,size,rx,ry,rz}
  })
  const weapons=sides.map(hand=>new Saber(hand))
  group.add(...weapons)
  const positions=[],colors=[]
  for(let i=0;i<340;i++) {
    const a = Math.random()*Math.PI*2
    const r = Math.pow(Math.random(),.72)*.86+.026
    const x = Math.cos(a)*r, y=Math.sin(a)*r
    const z = 1.55+Math.random()*2
    const len = .001+Math.random()**6*.125
    const c = new T.Color((x<0? [0xff5628,0xffb05d,0xfe43b7]:[0x53ffff,0x6295ff,0xf977ff])[i%3])
    positions.push(x*z,y*z,-z,x*z*(1+len),y*z*(1+len),-z)
    colors.push(...c.clone().multiplyScalar(Math.random()*.2).toArray(),...c.toArray())
  }
  const streaks = new T.BufferGeometry()
  streaks.setAttribute('position',new T.Float32BufferAttribute(positions,3))
  streaks.setAttribute('color',new T.Float32BufferAttribute(colors,3))
  const lines = new T.LineSegments(streaks,new T.LineBasicMaterial({vertexColors:true,transparent:true,
    opacity:.82,blending:T.AdditiveBlending,depthWrite:false}))
  group.add(lines)
  return {group,update(time,scale) {
    for(const [i,o] of items.entries()) {
      const size=o.depth*scale
      const t = time*.88+i*2.4
      o.mesh.position.set(o.x*size,(o.y+.009*Math.sin(t))*size,-o.depth)
      o.mesh.scale.setScalar(o.size*size)
      o.mesh.rotation.set(o.rx+.045*Math.sin(t),o.ry+.065*Math.cos(t),o.rz+.028*Math.sin(t))
    }
    for(const w of weapons) {
      const s=sign(w.hand), phase = Math.sin(time*.7+s)*.009
      const base=v3(s*.414*scale*.62,-.419*scale*.62,-.62)
      const end=v3(s*(.108+phase)*scale*1.24,(-.119+phase)*scale*1.24,-1.24)
      w.setPose(base,end,scale*.0078)
    }
    lines.scale.x=lines.scale.y=scale*(1+Math.sin(time*.67)*.062)
  }}
}

function cueGeometry(){
  // Four brackets indicate the spot where the cube will meet the beat.
  const pts=[]
  for(const x of [-1,1]) for(const y of [-1,1]){
    pts.push(x*.095,y*.175,0,x*.175,y*.175,0,x*.175,y*.175,0,x*.175,y*.095,0)
  }
  const geo = new T.BufferGeometry()
  geo.setAttribute('position',new T.Float32BufferAttribute(pts,3))
  return geo
}
const brackets = cueGeometry()

export class Scene {
  constructor(canvas){
    this.renderer=new T.WebGLRenderer({canvas,antialias:true,powerPreference:'high-performance',alpha:false})
    this.renderer.xr.enabled=true
    this.renderer.xr.setReferenceSpaceType('local')
    this.renderer.xr.setFramebufferScaleFactor(.9)
    this.renderer.xr.setFoveation(.65)
    this.camera=new T.PerspectiveCamera(68,1,.035,150)
    this.scene=new T.Scene()
    this.stage=new T.Group()
    this.scene.add(this.stage)
    this.env=arena(this.stage)
    this.title=makeTitle(this.stage)
    this.sabers=sides.map(hand=>new Saber(hand))
    this.stage.add(...this.sabers)
    this.bursts=new Bursts(this.stage)
    this.notes=[]
    this.targets=[]
    this.prevTips={}
    this.pointer=null
    this.hud=new VRHud()
    this.stage.add(this.hud)
    this.hud.visible=false
    this.menu=true
    this.resize()
    window.addEventListener('resize',()=>this.resize())
    const move=e=>{
      if(!this.menu&&!this.xr) this.pointer={x:e.clientX/innerWidth,y:e.clientY/innerHeight}
    }
    canvas.addEventListener('pointermove',move)
    canvas.addEventListener('pointerdown',move)
    canvas.addEventListener('pointerleave',()=>this.pointer=null)
  }
  resize(){
    if (this.xr||this.renderer.xr.isPresenting)return
    const {camera,renderer,menu}=this
    const w=innerWidth,h=innerHeight
    renderer.setPixelRatio(Math.min(devicePixelRatio,1.7,1920/w))
    renderer.setSize(w,h,false)
    camera.position.set(0,0,0)
    camera.quaternion.identity()
    this.stage.position.set(0,0,0)
    this.stage.quaternion.identity()
    camera.aspect=w/h
    const portrait=w<=h
    const sx=menu&&!portrait?.69:.5
    const sy=menu?(portrait?.225:.505):.26
    const height=menu?(portrait?1.55*h/w:1.28):Math.max(1.46,1.56*h/w)/-HIT_Z
    this.titleScale=menu?(portrait?1.22:Math.min(1.32,w/h*.96)):1
    camera.fov=T.MathUtils.radToDeg(2*Math.atan(height/2))
    camera.updateProjectionMatrix()
    camera.projectionMatrix.elements[8]=1-2*sx
    camera.projectionMatrix.elements[9]=2*sy-1
    camera.projectionMatrixInverse.copy(camera.projectionMatrix).invert()
    this.height=height
    this.sy=sy
  }
  transition(menu,xr){
    this.xr=xr
    this.menu=menu
    this.title.group.visible=menu
    this.hud.visible=xr
    this.pointer=null
    this.centered=false
    this.prevTips={}
    for(const obj of [...this.notes,...this.targets,...this.sabers,...this.bursts.list])obj.visible=false
    this.resize()
  }
  screen(x,y,distance){
    return v3((x-.5)*this.camera.aspect*this.height*distance,(this.sy-y)*this.height*distance,-distance)
  }
  desktopBlades(opts){
    const active=opts.sabers===1?opts.hand:this.pointer?.x<.5?'left':'right'
    const blades=[]
    for(const s of this.sabers) {
      const side=sign(s.hand)
      if(opts.sabers===1&&s.hand!==opts.hand){s.visible=false;continue}
      const base=this.screen(.5+side*.31,1.05,.26)
      if(!this.pointer || active!==s.hand){
        s.setPose(base,this.screen(.5+side*.33,.73,.79),.007)
        continue
      }
      const {x,y}=this.pointer
      const tip=this.screen(x,y,.985)
      // Keep the cutting part of the blade directly under the pointer.
      s.setPose(this.screen(x+side*.047,y+.105,.66),tip,.010)
      blades.push(s)
    }
    return blades
  }
  readXR(frame,options) {
    const space=this.renderer.xr.getReferenceSpace()
    const pose=frame.getViewerPose(space)
    if(pose&&!this.centered){
      const {position,orientation}=pose.transform
      this.stage.position.copy(position)
      const forward=v3(0,0,-1).applyQuaternion(new T.Quaternion().copy(orientation))
      this.stage.rotation.y=Math.atan2(-forward.x,-forward.z)
      this.stage.updateMatrixWorld(true)
      this.centered=true
    }
    const blades=[]
    let ax=false,by=false
    for(const s of this.sabers)s.visible=false
    for(const source of frame.session.inputSources){
      const hand=source.handedness
      const pad=source.gamepad
      ax ||= !!pad?.buttons[4]?.pressed
      by ||= !!pad?.buttons[5]?.pressed
      if(!pose||!source.gripSpace||!sides.includes(hand)||(options.sabers===1&&options.hand!==hand)) continue
      const grip=frame.getPose(source.gripSpace,space)
      const aim=frame.getPose(source.targetRaySpace,space)
      if(!grip||!aim)continue
      const blade=this.sabers[hand==='left'?0:1]
      const direction=v3(0,.48,-.88).normalize().applyQuaternion(new T.Quaternion().copy(aim.transform.orientation))
      const base=v3().copy(grip.transform.position).addScaledVector(direction,.1)
      const tip=base.clone().addScaledVector(direction,1.02)
      blade.setPose(this.stage.worldToLocal(base),this.stage.worldToLocal(tip))
      blade.pad=pad
      blades.push(blade)
    }
    const pause=ax&&!this.ax,exit=by&&!this.by
    this.ax=ax
    this.by=by
    return {blades,pause,exit,tracked:blades.length===options.sabers}
  }
  slice(event,reduced) {
    const {blade,note}=event
    const last=this.prevTips[blade.hand]||blade.tip
    if(!reduced)this.bursts.hit(note,Math.atan2(blade.tip.y-last.y,blade.tip.x-last.x))
    if(this.xr)blade.pad?.hapticActuators?.[0]?.pulse?.(.48,44)?.catch(()=>{})
  }
  showNotes(notes,time){
    let i=0,j=0
    for(const note of notes){
      let mesh=this.notes[i]
      if(!mesh) {
        mesh=cube(note.hand)
        this.stage.add(mesh)
        this.notes.push(mesh)
      }
      if(mesh.userData.side!==note.hand){
        if(mesh.userData.side) {
          const other=cube(note.hand)
          mesh.material=other.material
          mesh.children[0].material=other.children[0].material
        }
        mesh.userData.side=note.hand
      }
      const eta=note.time-time
      const size=Math.min(1,(LEAD-eta)*4,1+eta*6)
      mesh.position.set(note.x,note.y,Math.min(note.z,-.62))
      mesh.scale.setScalar(Math.max(.001,CUBE_SIZE*size))
      mesh.visible=true
      mesh.rotation.z=sign(note.hand)*.18*Math.max(0,eta)
      i++
      if(eta>.54||eta<-.09)continue
      if(!this.targets[j]){
        const target=new T.LineSegments(brackets,new T.LineBasicMaterial({transparent:true,depthWrite:false}))
        this.stage.add(target)
        this.targets.push(target)
      }
      const target=this.targets[j++]
      target.visible=true
      target.position.set(note.x,note.y,HIT_Z)
      target.material.color.set(note.hand==='left'?0xffb58a:0x84faff)
      target.material.opacity=Math.min(1,(.54-eta)*6)
    }
    for(;i<this.notes.length;i++)this.notes[i].visible=false
    for(;j<this.targets.length;j++)this.targets[j].visible=false
  }
  render({now,dt,time,mode,game,track,beat,feedback,tracked,options}){
    const playing=mode==='playing'
    const pulse=playing?Math.exp(-Math.max(0,time-track.beats[beat])*9):0
    this.env(playing||mode==='paused'?time:now,pulse,options.reduced)
    if (this.menu) this.title.update(options.reduced?0:now,this.titleScale)
    if (this.xr) this.hud.update({mode,game,track,time,feedback,tracked,...options})
    if(!this.menu){
      this.showNotes(playing?game.visible:[],time)
      this.bursts.update(dt)
      for (const blade of this.sabers) if(blade.visible)this.prevTips[blade.hand]=blade.tip.clone()
    }
    this.renderer.render(this.scene,this.camera)
  }
}
