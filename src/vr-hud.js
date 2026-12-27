import * as THREE from 'three'

const ice = '#52f4ff'
const warm = '#ff9968'
const muted = '#bbc4e7'
const white = '#f5faff'
const body = 'Space, Arial, sans-serif'
const display = '"Barlow Condensed", Arial, sans-serif'
const scoreFormat = new Intl.NumberFormat('en-US')

function clock(seconds) {
  const t = Math.max(0, Math.round(seconds || 0))
  return Math.floor(t / 60) + ':' + String(t % 60).padStart(2, '0')
}

function panel(w, h, width, y, z) {
  const canvas = document.createElement('canvas')
  canvas.width = w
  canvas.height = h
  const map = new THREE.CanvasTexture(canvas)
  map.colorSpace = THREE.SRGBColorSpace
  const material = new THREE.MeshBasicMaterial({
    map, transparent: true, depthWrite: false, toneMapped: false, fog: false,
  })
  const plane = new THREE.Mesh(new THREE.PlaneGeometry(width, width * h / w), material)
  plane.position.set(0, y, z)
  plane.rotation.x = Math.atan(y / z)
  plane.visible = false
  plane.renderOrder = 2
  const ctx = canvas.getContext('2d')
  ctx.textBaseline = 'middle'
  plane.paint = (key, draw, state) => {
    if (plane.lastKey === key) return
    plane.lastKey = key
    ctx.clearRect(0, 0, w, h)
    draw(ctx, state)
    map.needsUpdate = true
  }
  return plane
}

function text(ctx, value, x, y, size, color = white, width = 980, font = body, align = 'center') {
  ctx.fillStyle = color
  ctx.font = '700 ' + size + 'px ' + font
  ctx.textAlign = align
  ctx.fillText(value, x, y, width)
}

function slab(ctx, x, y, w, h, cut, fill, edge) {
  ctx.beginPath()
  ctx.moveTo(x + cut, y)
  ctx.lineTo(x + w, y)
  ctx.lineTo(x + w, y + h - cut)
  ctx.lineTo(x + w - cut, y + h)
  ctx.lineTo(x, y + h)
  ctx.lineTo(x, y + cut)
  ctx.closePath()
  ctx.fillStyle = fill
  ctx.fill()
  if (edge) {
    ctx.lineWidth = 3
    ctx.strokeStyle = edge
    ctx.stroke()
  }
}

function backdrop(ctx, width, height) {
  const shade = ctx.createLinearGradient(0, 0, width, height)
  shade.addColorStop(0, '#0e2136fa')
  shade.addColorStop(0.42, '#070c23f7')
  shade.addColorStop(1, '#231338fa')
  slab(ctx, 4, 4, width - 8, height - 8, 30, shade, '#758ac5')
  ctx.fillStyle = ice
  ctx.fillRect(35, 1, width * 0.22, 7)
}

function tracking({ sabers, hand }) {
  return sabers === 2 ? 'Bring both controllers into view' : 'Bring the ' + hand + ' controller into view'
}

function menu(ctx, state) {
  const { mode, game, track, difficulty, sabers, hand, tracked, time } = state
  const ready = mode === 'ready'
  const paused = mode === 'paused'
  backdrop(ctx, 1120, 648)

  ctx.save()
  ctx.transform(1, 0, -0.16, 1, 60, 66)
  text(ctx, 'JIGGA', 0, 0, 74, white, 240, display, 'left')
  text(ctx, '//', ctx.measureText('JIGGA').width + 10, 0, 66, ice, 90, display, 'left')
  ctx.restore()
  text(ctx, ready ? 'READY' : paused ? 'PAUSED' : 'RESULTS', 1060, 66, 42, ice, 320, body, 'right')
  ctx.fillStyle = '#41466a'
  ctx.fillRect(56, 118, 1008, 3)

  const title = Array.from(track.title)
  text(ctx, title.length > 34 ? title.slice(0, 33).join('') + '…' : track.title, 560, 182, 66)
  const setup = sabers === 2 ? 'Dual sabers' : 'Solo · ' + hand + ' hand'
  const timing = paused ? clock(Math.floor(time)) + ' / ' + clock(track.duration) : clock(track.duration)
  text(ctx, [difficulty.toUpperCase(), setup, Math.round(track.bpm) + ' BPM', timing].join('   /   '),
    560, 250, 35, muted)

  if (ready) {
    text(ctx, 'Swing through the cubes on the beat.', 560, 342, 46)
    if (sabers === 2) {
      text(ctx, 'Left saber', 390, 406, 37, warm)
      text(ctx, 'Right saber', 730, 406, 37, ice)
    } else {
      text(ctx, 'Use your ' + hand + ' hand for every cut.', 560, 406, 37, hand === 'left' ? warm : ice)
    }
  } else {
    const values = [scoreFormat.format(game.score), game.accuracy + '%', paused ? game.combo : game.maxCombo]
    const labels = ['SCORE', 'ACCURACY', paused ? 'COMBO' : 'BEST COMBO']
    for (let i = 0; i < 3; i++) {
      text(ctx, values[i], 215 + i * 345, 342, 78, i === 0 ? ice : white, 305, display)
      text(ctx, labels[i], 215 + i * 345, 409, 32, muted, 300)
    }
  }

  const action = ready ? 'start' : paused ? 'resume' : 'replay'
  slab(ctx, 150, 466, 820, 92, 23, tracked ? ice : '#452338')
  text(ctx, tracked ? 'Pull trigger to ' + action : tracking(state), 560, 512, 46, tracked ? '#061226' : warm, 750)
  text(ctx, ready ? 'A / X   Pause' : 'B / Y   Return to menu', 560, 602, 36, muted)
}

function gameplay(ctx, state) {
  const { game, time, track, tracked, feedback } = state
  backdrop(ctx, 960, 154)
  const values = [scoreFormat.format(game.score), game.combo, clock(track.duration - Math.max(0, Math.floor(time)))]
  const labels = ['SCORE', 'COMBO', 'TIME LEFT']
  for (let i = 0; i < 3; i++) {
    text(ctx, labels[i], 166 + i * 314, 41, 33, muted)
    text(ctx, values[i], 166 + i * 314, 96, 73, i === 1 ? ice : white, 290, display)
  }
  if (feedback || !tracked) {
    const message = tracked ? feedback : tracking(state)
    ctx.font = '700 42px ' + body
    const w = Math.min(900, ctx.measureText(message).width + 94)
    slab(ctx, (960 - w) / 2, 156, w, 66, 16, '#090c24ea')
    text(ctx, message, 480, 189, 42, !tracked || /miss/i.test(message) ? warm : ice, w - 50)
  }
}

export class VRHud extends THREE.Group {
  constructor() {
    super()
    this.card = panel(1120, 648, 1.82, -0.10, -2.35)
    // A cube frozen in mid-flight must not cover pause controls.
    this.card.material.depthTest = false
    this.card.renderOrder = 8
    this.strip = panel(960, 224, 1.76, 0.64, -2.70)
    this.add(this.card, this.strip)
  }

  update(state) {
    const { mode, game, track, time, tracked, feedback, sabers, hand, difficulty } = state
    this.strip.visible = mode === 'playing'
    this.card.visible = !this.strip.visible
    // The clock is quantized so headset frame rate does not drive texture uploads.
    const key = [tracked, sabers, hand, game?.score, game?.combo, track.duration]
    if (this.strip.visible) {
      key.push(Math.max(0, Math.floor(time)), feedback)
      this.strip.paint(key.join('|'), gameplay, state)
    } else {
      key.push(mode, mode === 'paused' ? Math.floor(time) : 0, difficulty, game?.accuracy, game?.maxCombo, track.bpm, track.title)
      this.card.paint(key.join('|'), menu, state)
    }
  }

  dispose() {
    for (const mesh of [this.card, this.strip]) {
      mesh.material.map.dispose()
      mesh.material.dispose()
      mesh.geometry.dispose()
    }
    this.removeFromParent()
  }
}
