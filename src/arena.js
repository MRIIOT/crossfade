import * as T from 'three'

// These shaders paint directly in display RGB. All the glows share geometry
// with their light source, so the headset needs no extra bloom render passes.
const vertex = `
  varying vec3 p;
  void main(){
    p = position;
    gl_Position = projectionMatrix * modelViewMatrix * vec4(p,1.);
  }
`

const sky = `
  varying vec3 p;
  uniform sampler2D noiseMap;
  float noise(vec2 q) { return texture2D(noiseMap,q/256.).r; }
  float clouds(vec2 q){
    float v = .47*noise(q);
    q = mat2(1.75,-1.,1.,1.75)*q;
    v += .28*noise(q);
    q = mat2(1.75,-1.,1.,1.75)*q;
    return v + .15*noise(q) + .07*noise(q*2.3) + .03*noise(q*5.);
  }
  void main(){
    vec3 dir = normalize(p);
    float h = dir.y;
    vec2 q = dir.xy/max(.3,-dir.z);
    float facing = smoothstep(.05,.96,-dir.z);
    float a = atan(dir.x,-dir.z);
    float vapor = clouds(vec2(a*4.,h*9.-2.3*a));
    float mist = clouds(vec2(7.*a,h*28.+vapor*5.));
    float cloud = vapor*.63+mist*.37;
    float center = exp(-abs(a)*2.6);
    float band = exp(-abs(h-.03+.067*(vapor-.5))*4.);
    vec3 col = vec3(.014,.011,.056) + vec3(.035,.04,.15)*vapor;
    col += vec3(.13,.034,.34)*band;
    col += vec3(.33,.06,.57)*smoothstep(.38,.84,cloud)*(.35+band);
    col += vec3(.64,.075,.23)*band*(.3+center)*(.55+cloud);
    col += vec3(.74,.29,.09)*center*band*band;
    col += vec3(.66,.31,.11)*exp(-abs(h)*32.)*center;
    // A ringed planet rising above the mountains.
    vec2 v = q - vec2(.0,.106);
    float r = length(v);
    float rad = .239;
    float d = r-rad;
    float halo = exp(-abs(d)*20.);
    col += vec3(.83,.25,.15)*facing*halo;
    float disc = 1.-smoothstep(-.001,.001,d);
    float lat = v.y + .03*mist + v.x*.18;
    vec3 surface = mix(vec3(1.05,.47,.24),vec3(.23,.056,.40),smoothstep(-.1,.30,lat));
    surface += (.1*clouds(vec2(v.x*15.,lat*115.))-.06)*vec3(1.,.7,.4);
    surface += vec3(.4,.21,.12)*pow(1.-smoothstep(-.12,.17,lat),2.);
    surface += vec3(.86,.49,.28)*pow(clamp(r/rad,0.,1.),15.);
    col = mix(col,surface,disc*facing);
    col += vec3(.97,.59,.41)*facing*exp(-abs(d)*370.);
    vec2 tilt = mat2(.96,.28,-.28,.96)*v;
    float orbit = length(tilt*vec2(1.,5.9));
    float ring = exp(-abs(orbit-.443)*45.)*.28+exp(-abs(orbit-.435)*190.)*.64;
    ring += .78*exp(-abs(orbit-.48)*330.) + .32*exp(-abs(orbit-.531)*380.);
    col += facing*vec3(1.,.52,.27)*ring*(1.-step(0.,tilt.y)*disc);
    col += (noise(gl_FragCoord.xy)-.5)*.026;
    gl_FragColor=vec4(col,1.);
  }
`

const track = `
  varying vec3 p;
  uniform float clock;
  uniform float pulse;
  uniform float calm;
  float neon(float d, float thickness){
    d = abs(d);
    return .65*exp(-d/thickness) + .36*exp(-d/(thickness*7.5));
  }
  void main(){
    float z=-p.z;
    float x = abs(p.x);
    float fog = smoothstep(3.,54.,z);
    float line = fract((z+clock*2.*calm)/2.5);
    float seam = min(line,1.-line);
    float horizon = exp(-x*.94)*smoothstep(1.,15.,z);
    vec3 col = vec3(.031,.022,.086);
    col += vec3(.22,.059,.25)*fog;
    col += vec3(.62,.11,.26)*horizon*(.85+.12*cos(12.*z+2.*clock));
    col += vec3(.35,.1,.52)*exp(-abs(x-1.55)*2.7)*(.62+.2*pulse);
    col += vec3(.32,.127,.52)*neon(seam,.0018+fog*.009);
    col += vec3(.5,.16,.56)*(neon(x-.52,.003)+neon(x-1.16,.004));
    col *= 1.-.72*smoothstep(1.57,1.6,x);
    col += vec3(.72,.31,1.)*neon(x-1.5,.018);
    col += vec3(1.,.76,1.)*neon(x-1.5,.004);
    col += vec3(.47,.28,.8)*neon(x-1.82,.008);
    col += vec3(.62,.19,.9)*neon(x-2.4,.02);
    float pillar = 2.57+.074*z;
    float glow = exp(-abs(x-pillar)*1.3);
    col += vec3(.34,.13,.69)*glow*(.32+.68*pow(max(0.,cos((z-2.9)*2.327)),4.));
    col += vec3(.60,.20,.69)*exp(-abs(z-11.)*.23)*exp(-x*.55);
    col += vec3(.58,.48,.85)*step(.76,line)*neon(x-1.27,.012);
    col += vec3(1.,.46,.78)*neon(z-.85,.012)*step(x,1.56);
    col *= .45+.55*smoothstep(-2.,3.,z);
    gl_FragColor = vec4(col,1.);
  }
`

function rng(seed) {
  return () => ((seed = Math.imul(1664525, seed) + 1013904223 >>> 0) / 4294967296)
}

function mountains(stage, rand) {
  // Concentric, irregular peaks with faceted ridges, including behind the player.
  const pos = [], colors = []
  const point = (a, y, r) => [Math.sin(a)*r, y, -Math.cos(a)*r]
  function triangle(a,b,c, tint, brightness) {
    pos.push(...a,...b,...c)
    const color = tint.clone().multiplyScalar(brightness)
    for (let k=0;k<3;k++) colors.push(...color.toArray())
  }
  for (let i=0; i<4; i++) {
    const radius = [64,44,28,15][i]
    const n = 180-i*25
    const tint = new T.Color([0xa7458c,0x552575,0x281455,0x120c31][i])
    const ridge = []
    for(let j=0;j<n;j++) {
      const a = j/n*Math.PI*2 - Math.PI
      const rise = Math.min(.6,Math.abs(a))
      const height = (rise*(.12+rand()*.38)+rand()*.045-i*.034-.01)*radius
      ridge.push([point(a,height,radius*(.96+rand()*.12)),
        point(a+.02,height*.51-.87,radius*(.81+rand()*.08)),
        point(a,-13,radius*.75)])
    }
    for(let j=0;j<n;j++) {
      const [a,b,c] = ridge[j], [d,e,f] = ridge[(j+1)%n]
      const shimmer = .48+rand()*1.1
      triangle(a,b,d,tint,shimmer)
      triangle(b,d,e,tint,shimmer*.62)
      triangle(b,c,e,tint,.56)
      triangle(c,e,f,tint,.35)
    }
  }
  const geo = new T.BufferGeometry()
  geo.setAttribute('position',new T.Float32BufferAttribute(pos,3))
  geo.setAttribute('color',new T.Float32BufferAttribute(colors,3))
  stage.add(new T.Mesh(geo,new T.MeshBasicMaterial({vertexColors:true,side:T.DoubleSide})))
}

// One batch of oblique, illuminated frames running down both sides of the track.
function rails(stage) {
  const pos = [], colors = []
  function strip(x,y,z,w,h,color) {
    const c = new T.Color(color)
    for(const [u,v] of [[0,0],[1,0],[1,1],[0,0],[1,1],[0,1]]){
      pos.push(x+Math.sign(x)*(.44*h*v+w*u),y+h*v,z)
      colors.push(c.r,c.g,c.b)
    }
  }
  for(const s of [-1,1]) {
    for (let i=0;i<10;i++) {
      const z = -2.9-i*2.7
      const height = 4.8+Math.cos(i*.87)*1.4
      const x = 2.57+.074*(-z)
      strip(x*s,-2,z,.47,height,0x160e35)
      strip((x+.03)*s,-2,z+.01,.024,height,0xb37cff)
      strip((x+.06)*s,-2,z+.01,.13,height,0x452083)
      strip((x+.36)*s,-2,z+.01,.023,height*.62,0x7941d1)
      strip((x+.82)*s,-2,z-.5,.023,height*.83,0xd24ec3)
      strip((x+.51)*s,-2,z+.01,.022,height*.39,0x7741af)
    }
  }
  const geo = new T.BufferGeometry()
  geo.setAttribute('position',new T.Float32BufferAttribute(pos,3))
  geo.setAttribute('color',new T.Float32BufferAttribute(colors,3))
  stage.add(new T.Mesh(geo,new T.MeshBasicMaterial({vertexColors:true,side:T.DoubleSide})))
}

export function arena(stage) {
  const rand = rng(2389)
  const data = Uint8Array.from({length:256*256},()=>rand()*256)
  const tex = new T.DataTexture(data,256,256,T.RedFormat)
  tex.wrapS = tex.wrapT = T.RepeatWrapping
  tex.minFilter = tex.magFilter = T.LinearFilter
  tex.needsUpdate = true
  const uniforms = {clock:{value:0},pulse:{value:0},calm:{value:1},noiseMap:{value:tex}}
  stage.add(new T.Mesh(new T.SphereGeometry(110,48,30),new T.ShaderMaterial({
    vertexShader:vertex,fragmentShader:sky,uniforms,side:T.BackSide,depthWrite:false
  })))
  const points = [], colors = []
  for(let i=0;i<6400;i++){
    const a=rand()*Math.PI*2-Math.PI, h=rand()*1.53-.3
    if(Math.cos(a) > 0 && Math.hypot(Math.tan(a),Math.tan(h)-.106)<.255) continue
    const color = .18 + rand()**4*.75
    points.push(86*Math.sin(a)*Math.cos(h),86*Math.sin(h),-86*Math.cos(a)*Math.cos(h))
    colors.push(color*.8,color*.75,color)
  }
  const stars = new T.BufferGeometry()
  stars.setAttribute('position',new T.Float32BufferAttribute(points,3))
  stars.setAttribute('color',new T.Float32BufferAttribute(colors,3))
  stage.add(new T.Points(stars,new T.PointsMaterial({
    size:.245,vertexColors:true,transparent:true,opacity:.8,blending:T.AdditiveBlending,depthWrite:false
  })))
  mountains(stage,rand)
  rails(stage)
  const floor = new T.PlaneGeometry(180,130)
  floor.rotateX(-Math.PI/2)
  floor.translate(0,-1.52,-30)
  stage.add(new T.Mesh(floor,new T.ShaderMaterial({vertexShader:vertex,fragmentShader:track,uniforms})))
  return (time,pulse,calm) => {
    uniforms.clock.value=time
    uniforms.pulse.value=pulse
    uniforms.calm.value=calm?0:1
  }
}
