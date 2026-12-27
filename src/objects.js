import * as T from 'three'
import { RoundedBoxGeometry } from 'three/addons/geometries/RoundedBoxGeometry.js'
import { CUBE_SIZE } from './game.js'

const paint = {left:0xff531c, right:0x00dfff}
const tint = {left:new T.Vector3(1,.23,.035), right:new T.Vector3(.01,.77,1)}
const block = new RoundedBoxGeometry(1,1,1,5,.14)
const vertexShader = `
  varying vec3 p,n,N,V;
  void main(){
    p = position;
    n = normal;
    N = normalMatrix*normal;
    vec4 mv = modelViewMatrix*vec4(position,1.);
    V = -mv.xyz;
    gl_Position = projectionMatrix*mv;
  }
`
const fragmentShader = `
  varying vec3 p,n,N,V;
  uniform vec3 tint;
  float box(vec2 q, vec2 b, float r){
    vec2 d = abs(q) - b + r;
    return length(max(d,0.))+min(max(d.x,d.y),0.)-r;
  }
  void main(){
    vec3 normal = normalize(N), view = normalize(V);
    vec3 rv = reflect(-view,normal);
    // Saturated lacquer with bright rolled edges and a recessed luminous face.
    float up = smoothstep(-.57,.58,p.y);
    float face = smoothstep(.87,1.,n.z);
    float edge = 1.-max(max(abs(n.x), abs(n.y)),abs(n.z));
    float fresnel = pow(1.-max(dot(normal,view),0.),2.);
    vec3 dark = mix(vec3(.008,.045,.25),vec3(.42,.012,.04),tint.r);
    vec3 col = mix(dark,tint,.16+.42*up+.25*face);
    col += vec3(.24,.2,.23)*max(0.,normal.y);
    col += tint*(fresnel+.44*smoothstep(.0,.07,edge));
    col += vec3(.95,.91,.86)*(.84*pow(max(0.,dot(normal,normalize(vec3(-.25,.71,.68)))),24.)
      + .56*pow(max(0.,dot(normal,normalize(vec3(.93,.34,.17)))),36.)+.74*pow(fresnel,3.));
    float shine = smoothstep(.82,.88,rv.y)*.14 + exp(-abs(rv.y-.68)*32.)*.23;
    col += vec3(shine);
    vec2 uv = n.z>.85?p.xy:(abs(n.x)>abs(n.y)?p.zy:p.xz);
    float d = box(uv,vec2(.431),.125);
    float aa = min(.024,max(.001,fwidth(d)));
    if (n.z>.85) {
      vec3 fill = mix(dark,tint,.6+.34*up-.16*p.x);
      fill += vec3(.19,.14,.11)*smoothstep(.22,.24,p.y+p.x*.35)*up;
      fill += vec3(.10,.045,.04)*up;
      fill += tint*(.55*exp(-abs(d)*13.)+.25*exp(-length(uv)*6.));
      col = mix(col,fill,1.-smoothstep(-aa,aa,d));
      col *= 1.-.42*exp(-abs(d-.017)*90.);
      col += (.48+.5*up)*vec3(.96,.92,.88)*exp(-abs(d)*100.);
      col += tint*exp(-abs(d+.022)*120.);
      // Split lightning emblem, mirrored for left and right.
      vec2 g = uv;
      g.x = g.x*(1.-2.*tint.r)-.47*g.y;
      float slash = box(vec2(abs(g.x)-.093,g.y),vec2(.061,.199),.014);
      float fade = min(.034,max(.002,fwidth(slash)));
      col += (.5*tint+.27)*exp(-max(0.,slash)*23.);
      col = mix(vec3(1.),col,smoothstep(-fade,fade,slash));
    } else if(abs(n.x)>.96 || abs(n.y)>.96) {
      float distanceToFront = .5-p.z;
      col *= .54+.46*smoothstep(.025,.043,abs(distanceToFront-.188));
      col += (tint+.16)*exp(-abs(distanceToFront-.191)*95.);
      col += (tint+.44)*exp(-abs(distanceToFront-.84)*43.);
    }
    gl_FragColor = vec4(col,1.);
  }
`

function makeGlow(){
  const canvas = document.createElement('canvas')
  canvas.width = canvas.height = 128
  const ctx = canvas.getContext('2d')
  const radial = ctx.createRadialGradient(64,64,0,64,64,64)
  for (const [point,alpha] of [[0,1],[.24,.62],[.53,.17],[.8,.036],[1,0]])
    radial.addColorStop(point,'rgba(255,255,255,'+alpha+')')
  ctx.fillStyle=radial
  ctx.fillRect(0,0,128,128)
  return new T.CanvasTexture(canvas)
}
const glowMap = makeGlow()
const materials = {}
for (const hand of ['left','right']) {
  materials[hand] = {
    block:new T.ShaderMaterial({vertexShader,fragmentShader,uniforms:{tint:{value:tint[hand]}}}),
    glow:new T.SpriteMaterial({map:glowMap,color:paint[hand],transparent:true,opacity:.75,
      depthWrite:false,blending:T.AdditiveBlending}),
    edge:new T.MeshBasicMaterial({color:paint[hand]}),
  }
}

export function cube(hand) {
  const c = new T.Mesh(block,materials[hand].block)
  const glow = new T.Sprite(materials[hand].glow)
  glow.scale.setScalar(3.35)
  c.add(glow)
  c.scale.setScalar(CUBE_SIZE)
  return c
}

// Generate the plasma strip in eye space so each eye sees a round blade.
const beamVert = `
  varying vec2 u;
  uniform vec3 end;
  uniform float width;
  varying float len;
  void main(){
    vec3 a = (modelViewMatrix*vec4(0.,0.,0.,1.)).xyz;
    vec3 b = (modelViewMatrix*vec4(end,1.)).xyz;
    vec3 side = normalize(cross(b-a,-a));
    float w = width*13.;
    len = length(b-a)/width;
    u = vec2((uv.x-.5)*26.,mix(-13.,len+13.,uv.y));
    vec3 pos = a + normalize(b-a)*u.y*width + side*w*(uv.x*2.-1.);
    gl_Position=projectionMatrix*vec4(pos,1.);
  }`
const beamFrag = `
  varying vec2 u;
  varying float len;
  uniform vec3 color;
  void main(){
    float d = length(vec2(u.x,u.y-clamp(u.y,0.,len)));
    vec3 light = color*(.9*exp(-d*.28)+.82*exp(-d*.95));
    light += vec3(1.)*(1.-smoothstep(.55,1.15,d));
    light *= 1.-smoothstep(10.,13.,d);
    gl_FragColor=vec4(light,1.);
  }`
const quad = new T.PlaneGeometry(1,1)
const cylinder = new T.CylinderGeometry(1,1,1,20)
const metal = new T.MeshBasicMaterial({color:0x544b74})
const grip = new T.MeshBasicMaterial({color:0x100d23})
const white = new T.MeshBasicMaterial({color:0xffffff})
const axis = new T.Vector3(0,1,0)

export class Saber extends T.Group {
  constructor(hand, handle=true) {
    super()
    this.hand=hand
    this.base = this.position
    this.tip = new T.Vector3()
    const mat = new T.ShaderMaterial({
      vertexShader:beamVert,fragmentShader:beamFrag,
      transparent:true,blending:T.AdditiveBlending,depthWrite:false,side:T.DoubleSide,
      uniforms:{color:{value:tint[hand]},end:{value:new T.Vector3()},width:{value:.012}}
    })
    mat.forceSinglePass=true
    this.beam = new T.Mesh(quad,mat)
    this.beam.frustumCulled=false
    this.beam.renderOrder=4
    this.add(this.beam)
    if (handle) {
      this.hilt = new T.Group()
      this.add(this.hilt)
      const segment=(at,r,h,material)=>{
        const c = new T.Mesh(cylinder,material)
        c.position.y=at
        c.scale.set(r,h,r)
        this.hilt.add(c)
      }
      segment(-.105,.019,.21,grip)
      segment(-.04,.024,.07,metal)
      segment(-.037,.026,.038,grip)
      segment(-.022,.027,.007,materials[hand].edge)
      segment(-.01,.027,.005,white)
      for(let i=0;i<5;i++)segment(-.084-i*.026,.0205,.005,metal)
    }
  }
  setPose(base,tip,radius=.012){
    this.position.copy(base)
    this.tip.copy(tip)
    const uniforms = this.beam.material.uniforms
    uniforms.width.value=radius
    const dir = uniforms.end.value.subVectors(tip,base)
    if(this.hilt) {
      this.hilt.quaternion.setFromUnitVectors(axis,dir.clone().normalize())
      this.hilt.scale.setScalar(radius/.012)
    }
    this.visible=true
  }
}

// Bright shards, scored halves and streaks are recycled between cuts.
const halfGeo = new RoundedBoxGeometry(1,.49,1,2,.058)
const sparkGeo = new T.BoxGeometry(.009,.009,.06)
const direction = new T.Vector3(0,0,1)
export class Bursts {
  constructor(stage) {
    this.list = Array.from({length:4},()=> {
      const g = new T.Group()
      g.visible = false
      for(let i=0;i<18;i++){
        const piece = new T.Mesh(i<2?halfGeo:sparkGeo,white)
        piece.userData.velocity = new T.Vector3()
        g.add(piece)
      }
      stage.add(g)
      return g
    })
    this.next=0
  }
  hit(note,angle) {
    const burst=this.list[this.next++%this.list.length]
    burst.visible=true
    burst.position.set(note.x,note.y,Math.min(-.64,note.z))
    burst.rotation.z=angle
    burst.userData.age=0
    burst.children.forEach((piece,i)=>{
      const sign = i%2?-1:1
      const vel = piece.userData.velocity
      if(i<2) {
        piece.material=materials[note.hand].block
        piece.rotation.set(0,0,0)
        piece.position.set(0,.076*sign,0)
        vel.set(0,sign*1.6,-.62)
      } else {
        piece.material=i%3?materials[note.hand].edge:white
        vel.set(Math.random()*2-1,Math.random()*2-1,Math.random()-.85).normalize()
        piece.position.copy(vel).multiplyScalar(.1)
        piece.quaternion.setFromUnitVectors(direction,vel)
        vel.multiplyScalar(1+Math.random()*3)
      }
    })
  }
  update(dt) {
    for (const burst of this.list) {
      if (!burst.visible) continue
      const age = burst.userData.age += dt
      if(age>.33){burst.visible=false;continue}
      burst.children.forEach((piece,i)=>{
        piece.position.addScaledVector(piece.userData.velocity,dt)
        piece.position.y -= age*dt*3
        piece.scale.setScalar((i<2?CUBE_SIZE:1)*(1-age/.33))
        if(i<2) piece.rotation.x += (i?1:-1)*dt*6
      })
    }
  }
}
