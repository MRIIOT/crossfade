import test from 'node:test';
import assert from 'node:assert/strict';
import { analyzeTempo } from '../src/tempo.js';

// A minimal AudioBuffer with silent channels. Synthetic impulses below exercise
// the detector without relying on local song files, codecs or a browser.
function buffer(duration, channels = 1, sampleRate = 8000) {
  const length = Math.round(duration * sampleRate);
  const data = Array.from({ length: channels }, () => new Float32Array(length));
  return { duration, length, sampleRate, numberOfChannels: channels, getChannelData: c => data[c] };
}

test('keeps phase through a long track with a fractional tempo and off-beat accents', () => {
  const audio = buffer(180, 2, 11025);
  const signal = audio.getChannelData(1);
  const bpm = 94.83, offset = 0.213;
  for (let i = 0; i < 180 * bpm / 60; i++) {
    const time = offset + i * 60 / bpm;
    signal[Math.round(time * audio.sampleRate)] = i % 2 ? 0.5 : 1;
    if (i % 4 === 2) signal[Math.round((time + 30 / bpm) * audio.sampleRate)] = 0.25;
  }
  const result = analyzeTempo(audio);
  assert.ok(Math.abs(result.bpm - bpm) < 0.02);
  assert.equal(result.offset, result.beats[0]);
  assert.equal(result.beats.length, Math.ceil((audio.duration - offset) * bpm / 60));
  result.beats.forEach((t, i) => assert.ok(Math.abs(t - (offset + i * 60 / bpm)) < 0.012));
});

test('finds a pulse at time zero, including both ends of the tempo range', () => {
  for (const bpm of [80, 125, 143, 160]) {
    const audio = buffer(30);
    for (let i = 0; i < 30 * bpm / 60; i++) {
      audio.getChannelData(0)[Math.round(i * 60 / bpm * audio.sampleRate)] = 1;
    }
    const result = analyzeTempo(audio);
    assert.ok(Math.abs(result.bpm - bpm) < 0.05);
    assert.ok(result.offset < 0.01);
    assert.ok(result.beats.at(-1) < audio.duration);
  }
});

test('uses a predictable 120 BPM grid when no pulse is measurable', () => {
  assert.deepEqual(analyzeTempo(buffer(2)), { bpm: 120, offset: 0, beats: [0, 0.5, 1, 1.5] });
  assert.deepEqual(analyzeTempo(buffer(0.1)), { bpm: 120, offset: 0, beats: [0] });
});

test('locks to double or half time for slow and fast material', () => {
  for (const [source, playable] of [[65, 130], [180, 90]]) {
    const audio = buffer(45);
    for (let i = 0; i * 60 / source < audio.duration; i++) {
      audio.getChannelData(0)[Math.round(i * 60 / source * audio.sampleRate)] = 1;
    }
    const result = analyzeTempo(audio);
    assert.ok(Math.abs(result.bpm - playable) < 0.05);
    result.beats.forEach(t => {
      const subdivisions = t * Math.max(source, playable) / 60;
      assert.ok(Math.abs(subdivisions - Math.round(subdivisions)) < 0.03);
    });
  }
});

test('tracks a tempo change in either direction without losing the transition beat', () => {
  for (const [first, second] of [[90, 130], [130, 90]]) {
    const audio = buffer(60);
    const signal = audio.getChannelData(0);
    const expected = [];
    for (let t = 0.15; t < audio.duration; t += 60 / (t < 30 ? first : second)) {
      signal[Math.round(t * audio.sampleRate)] = expected.length % 2 ? 0.6 : 1;
      expected.push(t);
    }
    const { bpm, beats, offset } = analyzeTempo(audio);
    assert.equal(offset, beats[0]);
    assert.ok(Math.abs(bpm - (first + second) / 2) < 1);
    assert.equal(beats.length, expected.length);
    beats.forEach((t, i) => assert.ok(Math.abs(t - expected[i]) < 0.012));
  }
});

test('follows accelerating pulses across missing beats and extra subdivisions', () => {
  const audio = buffer(120);
  const signal = audio.getChannelData(0);
  const expected = [];
  for (let t = 0.23; t < audio.duration;) {
    const i = expected.length;
    const step = 60 / (115 + 17 * t / audio.duration);
    if (i % 5 !== 4) signal[Math.round(t * audio.sampleRate)] = i % 2 ? 0.6 : 1;
    if (i % 3) signal[Math.round((t + step / 2) * audio.sampleRate)] = 0.3;
    expected.push(t);
    t += step;
  }
  const { beats } = analyzeTempo(audio);
  assert.equal(beats.length, expected.length);
  beats.forEach((t, i) => assert.ok(Math.abs(t - expected[i]) < 0.02));
});
