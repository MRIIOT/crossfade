import test from 'node:test';
import assert from 'node:assert/strict';
import { analyzeTempo } from '../src/tempo.js';
import { makeChart } from '../src/game.js';
import { cases, song } from './songs.js';

// Full-band synthetic songs with exact beat times. Hard charts also place
// cubes between beats, at the swung position where the song is swung.
function share(notes, beats, fractions) {
  const near = notes.filter(({ time }) => {
    const i = beats.findIndex(b => b > time + 0.045);
    if (i < 1) return true;
    const gap = beats[i] - beats[i - 1];
    return fractions.some(f => Math.abs(time - beats[i - 1] - f * gap) < 0.045);
  });
  return near.length / notes.length;
}

const onBeat = ['house 124', 'techno 138, offbeat bass', 'rock 118', 'trap 140 half-time', 'trap 146 hat rolls',
  'drum & bass 174', 'shuffle 120', 'swing jazz 150', 'garage 132 swung', 'dembow 96', 'funk 108 syncopated',
  'phonk 130 cowbell', 'waltz 100', '7/8 rock', '6/8 ballad 66', 'live drummer ±3% drift', 'long breakdown',
  'edit skips 0.17s', 'quiet master', 'loud vocals'];

for (const name of onBeat) test(`puts cubes on the beat: ${name}`, () => {
  const { audio, beats, swing } = song({ ...cases[name], duration: Math.min(60, cases[name].duration ?? 60) });
  const track = { ...analyzeTempo(audio), duration: audio.duration };
  const offbeats = cases[name].div === 3 ? [1 / 3, 2 / 3] : [swing];
  assert.ok(share(makeChart({ ...track, difficulty: 'normal' }), beats, [0]) > 0.95);
  assert.ok(share(makeChart({ ...track, difficulty: 'hard' }), beats, [0, ...offbeats]) > 0.95);
});

test('swings the cubes between beats', () => {
  const chart = makeChart({ duration: 20, beats: Array.from({ length: 40 }, (_, i) => i / 2), swing: 0.66, difficulty: 'hard' });
  const between = chart.map(n => n.time * 2 % 1).filter(f => f > 0.01 && f < 0.99);
  assert.ok(between.length);
  between.forEach(f => assert.ok(Math.abs(f - 0.66) < 1e-6));
});
