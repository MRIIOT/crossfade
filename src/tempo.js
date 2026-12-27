// Detect the dance pulse of a decoded AudioBuffer. Work in short frames so
// that the tempo search needs no copies of the track or dependencies on Web Audio.
const RATE = 200;
const SHORTEST = RATE * 60 / 160;
const LONGEST = RATE * 60 / 80;


// Radix-2 FFT in place. Tables are shared by every frame of a track.
function makeFFT(size) {
  const cos = Float64Array.from({ length: size / 2 }, (_, i) => Math.cos(2 * Math.PI * i / size));
  const sin = Float64Array.from({ length: size / 2 }, (_, i) => -Math.sin(2 * Math.PI * i / size));
  const order = new Uint16Array(size);
  for (let i = 1; i < size; i++) order[i] = (order[i >> 1] >> 1) | (i & 1 ? size >> 1 : 0);
  return (re, im) => {
    for (let i = 0; i < size; i++) {
      const j = order[i];
      if (i < j) {
        let t = re[i]; re[i] = re[j]; re[j] = t;
        t = im[i]; im[i] = im[j]; im[j] = t;
      }
    }
    for (let half = 1; half < size; half *= 2) {
      const step = size / (2 * half);
      for (let k = 0; k < half; k++) {
        const c = cos[k * step], s = sin[k * step];
        for (let i = k; i < size; i += 2 * half) {
          const j = i + half;
          const x = re[j] * c - im[j] * s, y = re[j] * s + im[j] * c;
          re[j] = re[i] - x; im[j] = im[i] - y;
          re[i] += x; im[i] += y;
        }
      }
    }
  };
}

// Measure how suddenly each part of the spectrum gets louder. Judging every
// frequency on its own finds drums in dense, compressed mixes where overall
// loudness barely moves. Also return the rises in the kick and snare ranges,
// which decide which pulses are beats and which are offbeats.
export function attacks(buffer) {
  const frames = Math.ceil(buffer.length / buffer.sampleRate * RATE);
  const flux = new Float32Array(frames);
  const kick = new Float32Array(frames);
  const snare = new Float32Array(frames);
  const signals = { flux, kick, snare };

  // Average down to about 22 kHz. Higher frequencies add little but time.
  const skip = Math.max(1, Math.round(buffer.sampleRate / 22050));
  const rate = buffer.sampleRate / skip;
  const count = Math.floor(buffer.length / skip);
  let power = 0;
  const channels = Array.from({ length: Math.min(2, buffer.numberOfChannels) }, (_, c) => {
    const samples = buffer.getChannelData(c), out = new Float32Array(count);
    for (let i = 0; i < count; i++) {
      let sum = 0;
      for (let j = 0; j < skip; j++) sum += samples[i * skip + j];
      out[i] = sum / skip;
      power += out[i] * out[i];
    }
    return out;
  });
  if (!power) return signals;

  // The 23 ms window senses an attack about 4 ms before it lands, so read late.
  const size = 2 ** Math.round(Math.log2(rate * 0.023));
  const fft = makeFFT(size);
  const window = Float64Array.from({ length: size }, (_, i) => 0.5 - 0.5 * Math.cos(2 * Math.PI * i / size));
  // Compress relative to the track's own level so quiet masters work too.
  const gain = 20 / (size * Math.sqrt(power / (count * channels.length)));
  const bin = hz => Math.min(size / 2, Math.max(1, Math.round(hz * size / rate)));
  const bands = [[bin(30), bin(170)], [bin(900), bin(5000)], [bin(6500), size / 2]];
  const re = new Float64Array(size), im = new Float64Array(size);
  const [left, right] = channels;
  let older = null, old = null;
  for (let i = -2; i <= frames; i++) {
    const start = Math.round((i / RATE - 0.004) * rate) - size / 2;
    for (let k = 0; k < size; k++) {
      re[k] = (left[start + k] || 0) * window[k];
      im[k] = right ? (right[start + k] || 0) * window[k] : 0;
    }
    // Two real channels share one complex transform. Adding the mirrored bins
    // recovers their combined power, even if they are out of phase.
    fft(re, im);
    const before = older;
    const current = new Float32Array(size / 2);
    for (let k = 1; k < size / 2; k++) {
      const m = size - k;
      current[k] = Math.log1p(gain * Math.sqrt(re[k] * re[k] + im[k] * im[k] + re[m] * re[m] + im[m] * im[m]));
    }
    if (before && i > 0) {
      const rise = (from, to) => {
        let sum = 0;
        for (let k = from; k < to; k++) sum += Math.max(0, current[k] - before[k]);
        return to > from ? sum / (to - from) : 0;
      };
      flux[i - 1] = rise(1, size / 2);
      kick[i - 1] = rise(bands[0][0], bands[0][1] + 1);
      // A hat is mostly hiss. A snare or clap has as much energy below it.
      snare[i - 1] = Math.max(0, rise(...bands[1]) - 0.7 * rise(...bands[2]));
    }
    older = old;
    old = current;
  }
  return signals;
}

function estimatePeriod(flux) {
  // Measure how strongly attacks pulse at each candidate tempo and at its
  // half and quarter beats. A tempo in a 2:3 or 3:4 ratio with the music can
  // share its bars, but its subdivisions fall between the notes.
  const total = flux.reduce((a, b) => a + b, 0);
  if (!total) return 0;
  const mean = total / flux.length;
  const span = Math.min(flux.length, 12 * RATE);
  const windows = Math.max(1, Math.round(flux.length / span));
  let best = 0, period = 0;
  for (let bpm = 80; bpm <= 160; bpm += 0.5) {
    let score = 0;
    for (const [division, weight] of [[1, 1], [2, 1], [4, 0.6]]) {
      const angle = 2 * Math.PI * bpm * division / (60 * RATE);
      const stepX = Math.cos(angle), stepY = Math.sin(angle);
      // Separate windows let tempo drift without cancelling its own pulse.
      for (let w = 0; w < windows; w++) {
        const end = Math.floor((w + 1) * flux.length / windows);
        let x = 1, y = 0, re = 0, im = 0;
        for (let i = Math.floor(w * flux.length / windows); i < end; i++) {
          re += (flux[i] - mean) * x;
          im += (flux[i] - mean) * y;
          const next = x * stepX - y * stepY;
          y = x * stepY + y * stepX;
          x = next;
        }
        score += weight * Math.hypot(re, im);
      }
    }
    if (score > best) { best = score; period = 60 * RATE / bpm; }
  }
  return period;
}

function refine(flux, coarse) {
  // Pulses that stay in phase through the whole track give the exact tempo.
  // Sum short blocks once, then rotate those sums to try each nearby tempo.
  const block = 2 * RATE;
  const mean = average(flux);
  const sums = [[1, 1], [2, 1], [4, 0.6]].map(([division, weight]) => {
    const angle = 2 * Math.PI * division / coarse;
    const blocks = [];
    for (let start = 0; start < flux.length; start += block) {
      let re = 0, im = 0;
      for (let i = start; i < Math.min(start + block, flux.length); i++) {
        re += (flux[i] - mean) * Math.cos(angle * i);
        im += (flux[i] - mean) * Math.sin(angle * i);
      }
      blocks.push([re, im]);
    }
    return { division, weight, blocks };
  });
  let best = 0, period = coarse;
  const steps = Math.ceil(flux.length / coarse);
  for (let k = -steps; k <= steps; k++) {
    // Cover 0.6% either side, in steps far smaller than one beat of drift.
    const change = 0.006 * k / steps;
    let score = 0;
    for (const { division, weight, blocks } of sums) {
      const turn = 2 * Math.PI * division * change / coarse;
      let x = 0, y = 0;
      blocks.forEach(([re, im], w) => {
        const angle = turn * (w + 0.5) * block;
        x += re * Math.cos(angle) - im * Math.sin(angle);
        y += re * Math.sin(angle) + im * Math.cos(angle);
      });
      score += weight * Math.hypot(x, y);
    }
    if (score > best) { best = score; period = coarse / (1 + change); }
  }
  const { phase } = sharpest(fold(flux, period));
  return { period, phase: phase * period };
}

// Overlay every beat. Triangular smoothing tolerates loose playing.
function fold(signal, period) {
  const n = Math.round(period);
  const bins = new Float64Array(n);
  for (let i = 0; i < signal.length; i++) {
    bins[Math.floor((i % period) * n / period) % n] += signal[i];
  }
  return bins.map((_, i) => {
    let sum = 0;
    for (let j = -3; j <= 3; j++) sum += bins[(i + j + n) % n] * (4 - Math.abs(j));
    return sum;
  });
}

function sharpest(bins) {
  const peak = Math.max(...bins);
  return { phase: bins.indexOf(peak) / bins.length, contrast: peak / (average(bins) || 1) };
}

// Triplets also pulse at 2, 4/3 and 2/3 times their real tempo. Prefer a slower
// or swung beat only if its thirds are played, its halves are not, and kicks
// and snares gather on it more tightly.
function correctRatio(period, { flux, kick, snare }) {
  const kicks = average(kick) || 1, snares = average(snare) || 1;
  const drums = kick.map((k, i) => k / kicks + snare[i] / snares);
  let best = 1.1 * sharpest(fold(drums, period)).contrast, found = null;
  for (const ratio of [2, 1.5, 0.75]) {
    const candidate = period * ratio;
    if (candidate < SHORTEST || candidate > RATE * 60 / 53) continue;
    const { phase, contrast } = sharpest(fold(drums, candidate));
    if (contrast <= best) continue;
    const bins = fold(flux, candidate);
    const near = f => {
      const at = Math.round((phase + f) * bins.length);
      let peak = 0;
      for (let j = -2; j <= 2; j++) peak = Math.max(peak, bins[(at + j) % bins.length]);
      return peak;
    };
    const late = [0.60, 0.63, 0.667].map(near);
    const played = average(bins);
    const triplet = Math.max(...late) > 1.4 * near(0.5) && Math.max(...late) > 1.2 * played &&
      (ratio < 1 || (near(0.333) > played && near(0.5) < played));
    if (triplet) {
      best = contrast;
      found = { period: candidate, phase: phase * candidate, swing: [0.60, 0.63, 0.667][late.indexOf(Math.max(...late))] };
    } else if (ratio !== 2 && contrast > 1.3 * best) {
      // Much tighter drums also expose a plain 2:3 or 3:4 tempo error.
      best = contrast;
      const step = candidate > LONGEST ? candidate / 2 : candidate;
      found = { period: step, phase: (phase * candidate) % step };
    }
  }
  return found;
}

function trackBeats(flux, period, phase) {
  // Compare the global grid with a path through the local attacks. Smooth
  // transients over 30 ms and scale each four-second section independently so
  // that the loudest chorus doesn't drown out a quieter tempo change.
  const pulse = new Float32Array(flux.length);
  const span = 4 * RATE;
  for (let start = 0; start < pulse.length; start += span) {
    const end = Math.min(start + span, pulse.length);
    let peak = 0, sum = 0;
    for (let i = start; i < end; i++) {
      let energy = 0;
      for (let j = -3; j <= 3; j++) energy += (flux[i + j] || 0) * (4 - Math.abs(j));
      peak = Math.max(peak, energy);
      sum += energy;
      pulse[i] = energy;
    }
    const mean = sum / (end - start);
    for (let i = start; i < end; i++) {
      pulse[i] = Math.max(0, pulse[i] - mean) / Math.max(1e-6, peak - mean);
    }
  }

  // Dynamic programming: for each possible beat, keep the strongest path
  // leading to it. Penalize abrupt changes, but let a sustained new pulse win.
  const score = new Float32Array(pulse.length);
  const interval = new Uint8Array(pulse.length);
  const cost = 0.08;
  let tail = pulse.length - LONGEST;
  for (let i = 0; i < pulse.length; i++) {
    let best = i < LONGEST ? pulse[i] : -Infinity;
    for (let lag = SHORTEST; lag <= LONGEST && lag <= i; lag++) {
      const prev = i - lag;
      const change = (lag - (interval[prev] || lag)) / period;
      const distance = (lag - period) / period;
      // Give longer beats a little more weight to avoid preferring fast fills
      // simply because there are more of them in the same span of time.
      const reward = pulse[i] * (1 + 0.5 * distance);
      const value = score[prev] + reward - Math.min(0.5, 24 * change * change) - 0.5 * distance * distance;
      if (value > best) {
        best = value;
        interval[i] = lag;
      }
    }
    score[i] = best - cost;
    if (i >= pulse.length - LONGEST && score[i] > score[tail]) tail = i;
  }

  // Keep the precise constant grid when the attacks are already close enough
  // (±40 ms). Don't force the chart to chase individual early or late hits.
  let steady = 0;
  for (let i = phase; Math.round(i) < pulse.length; i += period) {
    let peak = 0;
    for (let j = -8; j <= 8; j++) peak = Math.max(peak, pulse[Math.round(i) + j] || 0);
    steady += peak - cost;
  }
  if (score[tail] <= steady + 0.1 * pulse.length / period) return null;

  const beats = [];
  for (let i = tail; i >= 0; i -= interval[i]) {
    beats.push(i / RATE);
    if (!interval[i]) break;
  }
  return beats.reverse();
}

// Average the strongest frame within 15 ms of a fraction of each beat.
function strengths(signal, beats, fraction) {
  const out = [];
  for (let i = 0; i + 1 < beats.length; i++) {
    const at = Math.round((beats[i] + fraction * (beats[i + 1] - beats[i])) * RATE);
    let peak = 0;
    for (let j = at - 3; j <= at + 3; j++) peak = Math.max(peak, signal[j] || 0);
    out.push(peak);
  }
  return out;
}
const average = values => values.reduce((a, b) => a + b, 0) / Math.max(1, values.length);

// Hats and syncopated bass can outline the offbeats more sharply than the
// beats. Kicks and snares, especially a snare that returns every two or four
// beats, tell them apart. Move only when the evidence is clear.
function alignToDrums(beats, { kick, snare }) {
  const fractions = [0, 0.25, 0.5, 0.75];
  const evidence = fractions.map(f => {
    const hits = strengths(snare, beats, f);
    const kicks = strengths(kick, beats, f);
    const everyFourth = values => [0, 1, 2, 3].map(k => average(values.filter((_, i) => i % 4 === k)));
    // A kick on all four beats is as telling as a regular backbeat.
    return [average(kicks), Math.min(...everyFourth(kicks)), average(hits), Math.max(...everyFourth(hits))];
  });
  const totals = [0, 1, 2, 3].map(k => average(evidence.map(e => e[k])) || 1);
  const scores = evidence.map(e => e.reduce((sum, value, k) => sum + value / totals[k], 0));
  const best = scores.indexOf(Math.max(...scores));
  if (scores[best] < scores[0] * 1.08) return beats;
  const shift = fractions[best];
  const moved = beats.map((t, i) => {
    const gap = i + 1 < beats.length ? beats[i + 1] - t : t - beats[i - 1];
    return t + shift * gap;
  });
  const first = moved[0] - (beats[1] - beats[0]);
  if (first >= 0) moved.unshift(first);
  return moved;
}

// Nudge the grid by up to 40 ms to stay centred on the pulse as it drifts.
// Each step covers eight beats, so single early or late hits have no effect,
// and passages without a clear pulse inherit the timing around them.
function followPulse(beats, flux) {
  const REACH = 8, STEP = 8;
  const lags = 2 * REACH + 1;
  const rows = [];
  for (let start = 0; start < beats.length; start += STEP) {
    const from = Math.max(0, start - STEP / 2), to = Math.min(beats.length, start + STEP * 1.5);
    const row = new Float64Array(lags);
    for (let b = from; b < to; b++) {
      const gap = b + 1 < beats.length ? beats[b + 1] - beats[b] : 0;
      for (const [time, weight] of [[beats[b], 1], [beats[b] + gap / 2, gap ? 0.5 : 0]]) {
        const at = Math.round(time * RATE);
        for (let l = 0; l < lags; l++) {
          const i = at + l - REACH;
          row[l] += weight * ((flux[i - 1] || 0) + 2 * (flux[i] || 0) + (flux[i + 1] || 0));
        }
      }
    }
    const mean = average([...row]);
    rows.push(row.map(v => mean ? v / mean : 0));
  }
  // Choose the strongest smooth path through the lags.
  const back = [];
  let score = rows[0];
  for (let r = 1; r < rows.length; r++) {
    const links = new Uint8Array(lags);
    const next = new Float64Array(lags);
    for (let l = 0; l < lags; l++) {
      let best = -Infinity;
      for (let p = 0; p < lags; p++) {
        const value = score[p] - 0.4 * Math.abs(p - l);
        if (value > best) { best = value; links[l] = p; }
      }
      next[l] = best + rows[r][l];
    }
    back.push(links);
    score = next;
  }
  let lag = score.indexOf(Math.max(...score));
  const path = [lag];
  for (let r = back.length - 1; r >= 0; r--) path.unshift(lag = back[r][lag]);
  return beats.map((t, b) => {
    const r = Math.max(0, Math.min(path.length - 1, (b - STEP / 2) / STEP));
    const i = Math.floor(r), next = path[Math.min(i + 1, path.length - 1)];
    return Math.max(0, t + (path[i] + (r - i) * (next - path[i]) - REACH) / RATE);
  });
}

// Find where offbeats fall in a shuffle. Straight music returns 0.5.
function measureSwing(beats, flux) {
  const straight = average(strengths(flux, beats, 0.5));
  let best = 0, swing = 0.5;
  for (let f = 0.58; f <= 0.70; f += 0.01) {
    const strength = average(strengths(flux, beats, f));
    if (strength > best) { best = strength; swing = f; }
  }
  const played = 0.35 * average(strengths(flux, beats, 0));
  return best > 1.4 * straight && best > played ? swing : 0.5;
}

export function analyzeTempo(audioBuffer) {
  const signals = attacks(audioBuffer);
  const { flux } = signals;
  const coarse = estimatePeriod(flux);
  let { period, phase } = coarse ? refine(flux, coarse) : { period: RATE / 2, phase: 0 };
  const correction = coarse ? correctRatio(period, signals) : null;
  if (correction) ({ period, phase } = correction);
  // A peak just before zero is a downbeat at the start of the file.
  const offset = (phase > period - 3 ? phase - period : phase) / RATE;
  let beats = coarse && audioBuffer.duration >= 6 && period <= LONGEST ? trackBeats(flux, period, offset * RATE) : null;
  let bpm = 60 * RATE / period;
  if (beats) {
    bpm = 60 * (beats.length - 1) / (beats.at(-1) - beats[0]);
  } else {
    beats = [];
    for (let i = 0; offset + i * period / RATE < audioBuffer.duration; i++) {
      beats.push(Math.max(0, offset + i * period / RATE));
    }
  }
  if (!coarse || beats.length < 8) return { bpm, offset: beats[0], beats };
  beats = alignToDrums(beats, signals).filter(t => t < audioBuffer.duration);
  beats = followPulse(beats, flux);
  const swing = correction?.swing ?? measureSwing(beats, flux);
  return { bpm, offset: beats[0], beats, ...(swing !== 0.5 && { swing }) };
}
