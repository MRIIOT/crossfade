// Compare the block patterns of a folder of songs, with each other and with
// what each song plays. Needs ffmpeg on PATH.
//   node tools/analyze-rhythm.mjs og_sounds [normal]
import { execFileSync } from 'node:child_process';
import { readdirSync } from 'node:fs';
import { basename, join } from 'node:path';
import { makeChart } from '../src/game.js';
import { analyzeTempo, attacks } from '../src/tempo.js';

const [folder = 'og_sounds', difficulty = 'normal'] = process.argv.slice(2);
const RATE = 200; // Frames per second from attacks()
const ROW = 16; // Eighth notes in two bars
const mean = a => a.reduce((x, y) => x + y, 0) / Math.max(1, a.length);
const percent = x => `${Math.round(100 * x)}%`;

function correlation(a, b) {
  const ma = mean(a), mb = mean(b);
  let ab = 0, aa = 0, bb = 0;
  a.forEach((x, i) => { ab += (x - ma) * (b[i] - mb); aa += (x - ma) ** 2; bb += (b[i] - mb) ** 2; });
  return aa && bb ? ab / Math.sqrt(aa * bb) : 0;
}

function load(path) {
  const raw = execFileSync('ffmpeg', ['-v', 'error', '-i', path, '-f', 'f32le', '-ac', '2', '-ar', '44100', '-'], { maxBuffer: 1 << 30 });
  const all = new Float32Array(raw.buffer.slice(raw.byteOffset, raw.byteOffset + raw.length));
  const length = all.length >> 1;
  const channels = [0, 1].map(c => Float32Array.from({ length }, (_, i) => all[2 * i + c]));
  return { length, sampleRate: 44100, numberOfChannels: 2, duration: length / 44100, getChannelData: c => channels[c] };
}

function study(path) {
  const audio = load(path);
  const tempo = analyzeTempo(audio);
  const { flux, kick, snare } = attacks(audio);
  const notes = makeChart({ ...tempo, duration: audio.duration, difficulty });
  const { beats, swing = 0.5 } = tempo;
  const strength = (signal, time) => {
    let peak = 0;
    for (let i = Math.round((time - 0.025) * RATE); i <= (time + 0.025) * RATE; i++) peak = Math.max(peak, signal[i] || 0);
    return peak;
  };
  // Slots start at beat 4, like the chart. Sixteenths sit between them.
  const slots = [], between = [];
  for (let tick = 0; tick <= (beats.length - 5) * 2; tick++) {
    const beat = 4 + tick / 2, from = beats[Math.floor(beat)], to = beats[Math.ceil(beat)];
    const time = from + (to - from) * swing;
    if (time > audio.duration - 0.25) break;
    const here = notes.filter(n => Math.abs(n.time - time) < 0.02);
    slots.push({
      time, sound: strength(flux, time), kick: strength(kick, time), snare: strength(snare, time),
      mark: here.length === 2 ? 'B' : here.length ? here[0].hand[0].toUpperCase() : '-',
      place: here.map(n => `${n.x},${n.y}`).join(' '),
    });
    const next = tick % 2 ? beats[Math.ceil(beat)] : from + (beats[Math.floor(beat) + 1] - from) * swing;
    if (next > time) between.push(strength(flux, (time + next) / 2));
  }
  return { name: basename(path).replace(/^YTSave.*?_Media_.{11}_|_\d+_\d+k\.\w+$/g, '').slice(0, 26), tempo, slots, between, notes: notes.length };
}

const songs = readdirSync(folder).filter(f => /\.(m4a|mp3|wav|flac|ogg|opus|aac)$/i.test(f)).map(f => study(join(folder, f)));
const pairs = songs.flatMap((a, i) => songs.slice(i + 1).map(b => [a, b]));
const same = ([a, b], key) => {
  const n = Math.min(a.slots.length, b.slots.length);
  return mean(a.slots.slice(0, n).map((s, i) => +(s[key] === b.slots[i][key])));
};
// The average two-bar groove: how strong each sound is in each of 16 slots.
const groove = song => ['kick', 'snare', 'sound'].flatMap(key => {
  const bars = Array.from({ length: ROW }, (_, i) => mean(song.slots.filter((_, j) => j % ROW === i).map(s => s[key])));
  const m = mean(bars);
  return bars.map(v => v / (m || 1) - 1);
});
// Keep each row's number of blocks, but put them on its strongest sounds.
for (const song of songs) {
  for (let row = 0; row < song.slots.length; row += ROW) {
    const part = song.slots.slice(row, row + ROW), count = part.filter(s => s.mark !== '-').length;
    const chosen = new Set([...part].sort((a, b) => b.sound - a.sound).slice(0, count));
    part.forEach(s => { s.byEar = chosen.has(s); s.block = s.mark !== '-'; });
  }
}

console.log(`Difficulty: ${difficulty}\n\n1. Are the patterns alike?`);
for (const song of songs) {
  const text = song.slots.map(s => s.mark).join('');
  const rows = new Set(text.match(/.{16}/g));
  console.log(`  ${song.name.padEnd(27)} ${song.tempo.bpm.toFixed(1).padStart(6)} BPM  ${String(song.notes).padStart(4)} blocks  ${rows.size} different two-bar patterns in ${Math.floor(text.length / ROW)}`);
}
const summary = (label, values) => console.log(`  ${label.padEnd(52)} average ${percent(mean(values))}, range ${percent(Math.min(...values))} to ${percent(Math.max(...values))}`);
summary('Same block, saber and rest at the same step', pairs.map(p => same(p, 'mark')));
summary('Same positions too', pairs.map(p => same(p, 'place')));
summary('Same rhythm if blocks followed the loudest sounds', pairs.map(p => same(p, 'byEar')));
console.log(`  Likeness of the songs' own grooves (1 = identical)   average ${mean(pairs.map(([a, b]) => correlation(groove(a), groove(b)))).toFixed(2)}`);

console.log('\n2. Do the blocks follow what the song plays?');
console.log('  song                        on strong sound  chance  best possible  strong sounds without a block  density follows energy  strong 16ths');
const totals = [];
for (const { name, slots, between } of songs) {
  const sorted = slots.map(s => s.sound).sort((a, b) => a - b);
  const blocks = slots.filter(s => s.block).length;
  // As many slots count as strong as there are blocks to place.
  const strong = sorted[sorted.length - blocks];
  const onStrong = mean(slots.filter(s => s.block).map(s => +(s.sound >= strong)));
  const possible = mean(slots.filter(s => s.byEar).map(s => +(s.sound >= strong)));
  const missed = mean(slots.filter(s => s.sound >= strong).map(s => +!s.block));
  const rows = [];
  for (let i = 0; i + ROW <= slots.length; i += ROW) rows.push(slots.slice(i, i + ROW));
  const follows = correlation(rows.map(r => r.filter(s => s.block).length), rows.map(r => mean(r.map(s => s.sound))));
  const sixteenths = mean(between.map(v => +(v >= strong)));
  const chance = blocks / slots.length;
  totals.push([onStrong, chance, possible, missed, follows, sixteenths]);
  console.log(`  ${name.padEnd(27)} ${percent(onStrong).padStart(15)} ${percent(chance).padStart(7)} ${percent(possible).padStart(14)} ${percent(missed).padStart(30)} ${follows.toFixed(2).padStart(23)} ${percent(sixteenths).padStart(13)}`);
}
const t = totals[0].map((_, i) => mean(totals.map(r => r[i])));
console.log(`  ${'average'.padEnd(27)} ${percent(t[0]).padStart(15)} ${percent(t[1]).padStart(7)} ${percent(t[2]).padStart(14)} ${percent(t[3]).padStart(30)} ${t[4].toFixed(2).padStart(23)} ${percent(t[5]).padStart(13)}`);
