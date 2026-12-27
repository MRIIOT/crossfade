import test from 'node:test';
import assert from 'node:assert/strict';
import { CUBE_SIZE, Game, HIT_Z, LEAD, SPEED, makeChart } from '../src/game.js';

function pose(note, offset, hand = note.hand, z = HIT_Z) {
  const x = note.x + offset;
  return { hand, base: { x, y: note.y, z: z + 0.08 }, tip: { x, y: note.y, z: z - 0.08 } };
}

function cut(game, note, delta = 0, hand = note.hand, z = HIT_Z + delta * SPEED) {
  game.update(note.time + delta - 0.01, [pose(note, -0.30, hand, z)]);
  return game.update(note.time + delta + 0.01, [pose(note, 0.30, hand, z)]);
}

test('the chart is reproducible, balanced and within reach', () => {
  const options = { duration: 36, bpm: 120, offset: 0.125 };
  const easy = makeChart({ ...options, difficulty: 'easy' });
  const normal = makeChart({ ...options, difficulty: 'normal' });
  const hard = makeChart({ ...options, difficulty: 'hard' });
  assert.deepEqual(normal, makeChart(options));
  assert.equal(normal[0].time, 2.125);
  assert.ok(hard.length > normal.length && normal.length > easy.length);
  for (const notes of [easy, normal, hard]) {
    assert.ok(notes.at(-1).time <= options.duration - 0.25);
    const leftCount = notes.filter(n => n.hand === 'left').length;
    assert.ok(Math.abs(notes.length - 2 * leftCount) <= 1);
    notes.forEach((n, i) => {
      assert.equal(n.id, i);
      assert.equal(n.hand, n.x < 0 ? 'left' : 'right');
      assert.ok(Math.abs(n.x) <= 0.46 && n.y >= -0.53 && n.y <= -0.10);
      if (i > 0) {
        assert.ok(n.time >= notes[i - 1].time);
        if (n.time === notes[i - 1].time) assert.ok(n.x - notes[i - 1].x > CUBE_SIZE);
      }
    });
  }
});

test('Easy has short reaches, no chords and rest time between every note', () => {
  const notes = makeChart({ bpm: 160, difficulty: 'easy' });
  notes.forEach((note, i) => {
    assert.ok(Math.abs(note.x) <= 0.31);
    assert.ok(note.y >= -0.421 && note.y <= -0.20);
    if (i) assert.ok(note.time - notes[i - 1].time >= 0.75);
  });
});

test('single-pointer mode keeps both colors and every chord time without simultaneous targets', () => {
  for (const difficulty of ['easy', 'normal', 'hard']) {
    const dual = makeChart({ difficulty });
    const pointer = makeChart({ difficulty, chords: false });
    assert.deepEqual(pointer.map(n => n.time), [...new Set(dual.map(n => n.time))]);
    assert.deepEqual(new Set(pointer.map(n => n.hand)), new Set(['left', 'right']));
  }
});

test('very fast and slow songs adapt to a playable pulse without losing sync', () => {
  const options = { difficulty: 'hard', duration: 48 };
  const normalTempo = makeChart({ ...options, bpm: 120 });
  assert.deepEqual(makeChart({ ...options, bpm: 240 }), normalTempo);
  assert.deepEqual(makeChart({ ...options, bpm: 60 }), normalTempo);
  const beats = Array.from({ length: 200 }, (_, i) => i < 40 ? 0.5 * i : 20 + (i - 40) * 0.16);
  const notes = makeChart({ ...options, beats, chords: false });
  assert.ok(notes.some(n => n.time > 40));
  for (let i = 1; i < notes.length; i++) {
    assert.ok(notes[i].time - notes[i - 1].time >= 0.1699);
  }
});

test('a measured grid follows tempo changes and interpolates eighth notes', () => {
  const beats = Array.from({ length: 21 }, (_, i) => i * 0.5 + i ** 2 * 0.0001);
  const notes = makeChart({ beats, difficulty: 'hard' });
  assert.equal(notes[0].time, beats[4]);
  assert.ok(notes.some(n => n.time === (beats[14] + beats[15]) / 2));
  assert.ok(notes.at(-1).time <= beats.at(-1));
  assert.throws(() => makeChart({ beats: [0, 1, 1] }), RangeError);
  assert.throws(() => makeChart({ bpm: 0 }), RangeError);
});

test('the cube arrives on beat and a missed cube is judged exactly once', () => {
  const game = new Game({ duration: 3 });
  const [note] = game.notes;
  game.update(note.time - LEAD - 0.01);
  assert.equal(game.visible.length, 0);
  game.update(note.time - LEAD);
  assert.equal(game.visible[0].z, HIT_Z - SPEED * LEAD);
  game.update(note.time);
  assert.equal(note.z, HIT_Z);
  assert.equal(game.update(note.time + 0.17)[0].type, 'miss');
  assert.equal(game.visible.length, 0);
  assert.deepEqual(game.update(3), []);
  assert.equal(game.misses, 1);
  assert.equal(game.finished, true);
});

test('a swing between frames scores, even if neither endpoint overlaps', () => {
  const game = new Game();
  const [note] = game.notes;
  const blade = pose(note, -0.4);
  game.update(note.time - 0.01, [blade]);
  blade.base.x += 0.8;
  blade.tip.x += 0.8;
  const [event] = game.update(note.time + 0.01, [blade]);
  assert.equal(event.blade, blade);
  assert.equal(event.type, 'hit');
  assert.equal(event.note, note);
  assert.equal(event.rating, 'perfect');
  assert.equal(event.points, 100);
  assert.equal(game.visible.includes(note), false);
  assert.deepEqual(game.update(note.time + 0.2), []);
});

test('a saber passes through the other color, which its own saber can still cut', () => {
  for (const hand of ['left', 'right']) {
    const game = new Game();
    const note = game.notes.find(n => n.hand === hand);
    const other = hand === 'left' ? 'right' : 'left';
    assert.deepEqual(cut(game, note, -0.05, other).filter(e => e.note === note), []);
    assert.equal(game.hits, 0);
    assert.ok(game.visible.includes(note));
    const [event] = cut(game, note, 0.05).filter(e => e.note === note);
    assert.equal(event.type, 'hit');
    assert.equal(event.blade.hand, hand);
  }
});

test('a tracked saber can cut with the middle of the blade', () => {
  const game = new Game();
  const [note] = game.notes;
  const blade = y => ({
    hand: 'left', base: { x: note.x, y: note.y, z: -0.35 }, tip: { x: note.x, y, z: -1.35 },
  });
  game.update(note.time - 0.03, [blade(note.y + 0.65)]);
  const events = game.update(note.time + 0.03, [blade(note.y - 0.65)]);
  assert.equal(events[0].type, 'hit');
});

test('a natural wrist swing scores across desktop and headset frame rates', () => {
  for (const hz of [30, 60, 72, 90, 120]) {
    const game = new Game();
    const [note] = game.notes;
    for (let frame = -Math.ceil(hz / 4); frame < hz / 4; frame++) {
      const dt = (frame + 0.25) / hz;
      const angle = dt * 7;
      game.update(note.time + dt, [{
        hand: 'left',
        base: { x: note.x, y: note.y, z: -0.30 },
        tip: { x: note.x, y: note.y + Math.sin(angle), z: -0.30 - Math.cos(angle) },
      }]);
    }
    assert.equal(game.perfect, 1, String(hz));
  }
});

test('resting, jittering, out-of-depth and disconnected controllers cannot cut', () => {
  for (const testCase of ['rest', 'jitter', 'depth', 'pause', 'gap', 'lost']) {
    const game = new Game();
    const [note] = game.notes;
    const idle = testCase === 'rest' || testCase === 'jitter';
    const z = testCase === 'depth' ? -1.8 : HIT_Z;
    const dt = testCase === 'gap' ? 0.1 : 0.01;
    game.update(note.time - dt, [pose(note, idle ? 0 : -0.3, note.hand, z)]);
    if (testCase === 'pause') game.clearBlades();
    if (testCase === 'lost') game.update(note.time, []);
    const offset = testCase === 'jitter' ? 0.002 : idle ? 0 : 0.3;
    game.update(note.time + dt, [pose(note, offset, note.hand, z)]);
    game.update(note.time + 0.17);
    assert.equal(game.hits, 0, testCase);
    assert.equal(game.misses, 1, testCase);
  }
});

test('timing determines points and cuts outside the timing window are ignored', () => {
  for (const [delta, rating, points] of [[0.08, 'great', 75], [-0.13, 'good', 50]]) {
    const game = new Game();
    const [event] = cut(game, game.notes[0], delta);
    assert.equal(event.rating, rating);
    assert.equal(game.score, points);
  }
  const game = new Game();
  assert.deepEqual(cut(game, game.notes[0], -0.18), []);
  assert.equal(game.hits, 0);
});

test('solo charts stay narrow and never require a second saber', () => {
  for (const hand of ['left', 'right']) {
    const game = new Game({ sabers: 1, hand, difficulty: 'hard' });
    game.notes.forEach((note, i) => {
      assert.equal(note.hand, hand);
      assert.ok(Math.abs(note.x) <= 0.23);
      if (i) assert.ok(note.time > game.notes[i - 1].time);
    });
    assert.deepEqual(cut(game, game.notes[0], 0, hand === 'left' ? 'right' : 'left'), []);
    assert.ok(cut(game, game.notes[1]).some(e => e.type === 'hit'));
  }
});

test('combo bonuses cap at 4x, then reset on a miss while preserving the best streak', () => {
  const game = new Game({ sabers: 1 });
  for (const note of game.notes.slice(0, 32)) cut(game, note);
  assert.equal(game.multiplier, 4);
  assert.equal(game.score, 100 * (7 + 8 * 2 + 8 * 3 + 9 * 4));
  game.update(game.notes[32].time + 0.2);
  assert.equal(game.combo, 0);
  assert.equal(game.maxCombo, 32);
  assert.equal(game.multiplier, 1);
  assert.equal(game.accuracy, 97);
});

test('a full two-saber run can hit every chord and yields a stable final result', () => {
  const game = new Game({ duration: 40, difficulty: 'hard' });
  const chords = new Map();
  for (const note of game.notes) {
    if (!chords.has(note.time)) chords.set(note.time, []);
    chords.get(note.time).push(note);
  }
  assert.ok(chords.size < game.notes.length);
  for (const [time, notes] of chords) {
    game.update(time - 0.01, notes.map(n => pose(n, -0.25)));
    const events = game.update(time + 0.01, notes.map(n => pose(n, 0.25)));
    assert.equal(events.length, notes.length);
    assert.ok(events.every(e => e.rating === 'perfect'));
  }
  game.update(game.duration);
  const total = game.notes.length;
  const result = game.results();
  assert.deepEqual(result, {
    score: game.score, hits: total, misses: 0, total, maxCombo: total,
    accuracy: 100, perfect: total, great: 0, good: 0,
  });
  assert.deepEqual(game.update(game.duration + 1), []);
  assert.deepEqual(game.results(), result);
});
