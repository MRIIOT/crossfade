// Metres relative to the player's eyes. Song and chart times are in seconds.
export const CUBE_SIZE = 0.30;
export const HIT_Z = -0.85;
export const SPEED = 4;
export const LEAD = 2;

const WINDOW = 0.16;
const REACH = CUBE_SIZE / 2 + 0.03;
const MIN_SWING_SPEED = 0.45;
const BASE_POINTS = { perfect: 100, great: 75, good: 50 };

// Each row is two bars of eighth notes. B is a chord, or a centre cut in solo.
const PHRASES = {
  easy: [
    'L-----R-----L---',
    'R-----L-----R---',
    'L---R---L---R---',
    'L---R---L---R---',
  ],
  normal: [
    'L---R---L---R---',
    'L-R-L---R-L-R---',
    'L---R-L-R---L-R-',
    'L-R-L-R-B---B---',
    'L-R-L-R-L-R-L-R-',
    'L---R-L-R---L-R-',
    'L-R-L---R-L-R---',
    'L-R-B---R-L-B---',
  ],
  hard: [
    'L-R-LR--B---L-R-',
    'L-R-LR--R-L-RL--',
    'B---L-R-B---R-L-',
    'L-R-LRLRB---R-L-',
    'LR--L-R-RL--R-L-',
    'B-L-R-B-LR--RL--',
    'L-R-L-R-B---B---',
    'LRLRB---RLRLB---',
  ],
};

const PATH = [
  [0.26, -0.31], [0.39, -0.53], [0.46, -0.27], [0.31, -0.10],
  [0.40, -0.30], [0.28, -0.48], [0.46, -0.42], [0.36, -0.14],
];

// Keep the pulse playable when a detector reports double time, or when the
// supplied beat map changes tempo. Avoid filling long breaks with extra notes.
function playableBeats(duration, bpm, offset, beats, swing) {
  const count = beats?.length ?? Math.floor((duration - offset) * bpm / 60) + 1;
  const grid = [];
  for (let i = 0; i < count; i++) {
    const time = beats ? beats[i] : offset + i * 60 / bpm;
    if (time > duration) break;
    if (grid.length) {
      const gap = time - grid[grid.length - 1];
      if (gap < 0.34) continue;
      if (swing === 0.5 && gap > 0.85 && gap <= 1.7) grid.push(time - gap / 2);
    }
    grid.push(time);
  }
  return grid;
}

export function makeChart({
  duration = 60, bpm = 120, offset = 0, beats, swing = 0.5,
  sabers = 2, hand = 'right', difficulty = 'normal', chords = true,
} = {}) {
  const phrases = PHRASES[difficulty];
  if (!Array.isArray(phrases) || ![1, 2].includes(sabers) || !['left', 'right'].includes(hand)) {
    throw new RangeError('Invalid game mode');
  }
  if (!Number.isFinite(duration) || duration <= 0 || !Number.isFinite(offset) ||
      !Number.isFinite(bpm) || bpm <= 0 ||
      beats?.some((t, i) => !Number.isFinite(t) || (i > 0 && t <= beats[i - 1]))) {
    throw new RangeError('Expected positive song length and tempo, and ascending beat times');
  }

  const notes = [];
  const steps = { left: 0, right: 0 };
  let singleChordSide = 'L';
  function add(time, side, lane) {
    let [width, y] = PATH[steps[side]++ % PATH.length];
    if (difficulty === 'easy') {
      width *= 0.67;
      y = (y - 0.31) / 2;
    }
    const x = lane * width * (sabers === 1 ? 0.5 : 1);
    notes.push({ id: notes.length, time, hand: side, x, y, z: HIT_Z - SPEED * LEAD });
  }

  // Leave four beats clear for the count-in. On a measured beat grid,
  // interpolate subdivisions between adjacent beats to follow tempo drift.
  const grid = playableBeats(duration, bpm, offset, beats, swing);
  for (let tick = 0; tick <= (grid.length - 5) * 2; tick++) {
    const row = Math.floor(tick / 16) % phrases.length;
    let mark = phrases[row][tick % 16];
    if (mark === '-') continue;
    const beat = 4 + tick / 2;
    const from = grid[Math.floor(beat)];
    const time = from + (grid[Math.ceil(beat)] - from) * swing;
    if (time > duration - 0.25) break;
    if (time < 0) continue;

    if (sabers === 1) {
      add(time, hand, mark === 'B' ? 0 : mark === 'L' ? -1 : 1);
    } else {
      if (mark === 'B' && !chords) {
        mark = singleChordSide;
        singleChordSide = mark === 'L' ? 'R' : 'L';
      }
      if (mark !== 'R') add(time, 'left', -1);
      if (mark !== 'L') add(time, 'right', 1);
    }
  }
  return notes;
}

const axes = ['x', 'y', 'z'];
const length = ({ base, tip }) => Math.hypot(tip.x - base.x, tip.y - base.y, tip.z - base.z);
const along = (blade, axis, u) => blade.base[axis] + (blade.tip[axis] - blade.base[axis]) * u;

// Sweep points along the blade through a moving box. Each point's motion
// between frames is continuous, so a fast cut can cross the entire cube.
function cutDelta(note, previous, current, start, dt) {
  const target = (note.time - start) / dt;
  const earliest = Math.max(0, target - WINDOW / dt);
  const latest = Math.min(1, target + WINDOW / dt);
  const steps = Math.max(1, Math.ceil(Math.max(length(previous), length(current)) / 0.06));
  let best = Infinity;

  sweep: for (let i = 0; i <= steps; i++) {
    const u = i / steps;
    let enter = earliest;
    let exit = latest;
    let travelSq = 0;
    for (const axis of axes) {
      let from = along(previous, axis, u);
      let travel = along(current, axis, u) - from;
      if (axis === 'z') {
        from -= HIT_Z + SPEED * (start - note.time);
        travel -= SPEED * dt;
      } else {
        from -= note[axis];
        travelSq += travel * travel;
      }

      // Intersect the three intervals inside the cube's axis-aligned slabs.
      if (Math.abs(travel) < 1e-8) {
        if (Math.abs(from) > REACH) continue sweep;
      } else {
        const a = (-REACH - from) / travel;
        const b = (REACH - from) / travel;
        enter = Math.max(enter, Math.min(a, b));
        exit = Math.min(exit, Math.max(a, b));
        if (exit < enter) continue sweep;
      }
    }
    // Only the lateral swing at the contact point counts. A cube flying
    // down the blade or a resting controller's tracking jitter earns nothing.
    if (travelSq < (MIN_SWING_SPEED * dt) ** 2) continue;
    const delta = (Math.max(enter, Math.min(exit, target)) - target) * dt;
    if (Math.abs(delta) < Math.abs(best)) best = delta;
  }
  return best;
}

const copyPoint = ({ x, y, z }) => ({ x, y, z });

export class Game {
  constructor(options = {}) {
    this.duration = options.duration ?? 60;
    this.soloHand = options.sabers === 1 ? options.hand ?? 'right' : null;
    this.notes = makeChart(options);
    this.visible = [];
    this.finished = false;
    this.score = this.combo = this.maxCombo = this.hits = this.misses = 0;
    this.perfect = this.great = this.good = 0;
    this._next = 0;
    this._previous = new Map();
    this._time = -Infinity;
  }

  get accuracy() {
    const judged = this.hits + this.misses;
    return judged ? Math.round(100 * this.hits / judged) : 0;
  }

  get multiplier() {
    return Math.min(4, 1 + Math.floor(this.combo / 8));
  }

  clearBlades() {
    this._previous.clear();
  }

  results() {
    const { score, hits, misses, maxCombo, accuracy, perfect, great, good } = this;
    return { score, hits, misses, total: this.notes.length, maxCombo, accuracy, perfect, great, good };
  }

  // Call with increasing audio-clock times and {hand, base, tip} blade poses.
  // Construct a new Game on replay. Clear history after pausing or recentering.
  update(time, blades = []) {
    const events = [];
    if (this.finished || time < this._time) return events;
    const dt = time - this._time;
    const active = this.soloHand ? blades.filter(b => b.hand === this.soloHand) : blades;
    while (this._next < this.notes.length && this.notes[this._next].time <= time + LEAD) {
      this.visible.push(this.notes[this._next++]);
    }

    let remaining = 0;
    for (const note of this.visible) {
      note.z = HIT_Z + SPEED * (time - note.time);
      let blade = null;
      let delta = Infinity;
      // Skip interpolation across pauses and gaps in tracking.
      if (dt > 0 && dt <= 0.125 && time >= note.time - WINDOW && this._time <= note.time + WINDOW) {
        for (const pose of active) {
          const last = this._previous.get(pose.hand);
          // Each saber cuts only its own color.
          if (!last || pose.hand !== note.hand) continue;
          const d = cutDelta(note, last, pose, this._time, dt);
          if (Math.abs(d) < Math.abs(delta)) {
            blade = pose;
            delta = d;
          }
        }
      }
      if (blade) {
        const error = Math.abs(delta);
        const rating = error <= 0.06 ? 'perfect' : error <= 0.11 ? 'great' : 'good';
        this.hits++;
        this[rating]++;
        this.combo++;
        this.maxCombo = Math.max(this.maxCombo, this.combo);
        const points = BASE_POINTS[rating] * this.multiplier;
        this.score += points;
        events.push({ type: 'hit', note, blade, points, rating, combo: this.combo, delta });
      } else if (time > note.time + WINDOW) {
        this.misses++;
        this.combo = 0;
        events.push({ type: 'miss', note, blade: null, points: 0, rating: 'miss', combo: 0, delta: time - note.time });
      } else {
        this.visible[remaining++] = note;
      }
    }
    this.visible.length = remaining;

    // Snapshot coordinates, since renderers typically mutate their vectors.
    this.clearBlades();
    for (const { hand, base, tip } of active) {
      this._previous.set(hand, { base: copyPoint(base), tip: copyPoint(tip) });
    }
    this._time = time;
    this.finished = time >= this.duration;
    return events;
  }
}
