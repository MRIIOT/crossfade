"""Build the sounds of a cut from the recordings in tools/cuts.

Each is one light slice: a crisp edge that lands on the beat, a breath of air after it, and
a soft, round knock below. The recordings were made with ElevenLabs.

Run from the repository with: python tools/make-cuts.py
Needs numpy and ffmpeg.
"""
import subprocess
import wave
from pathlib import Path

import numpy as np

RATE = 48000
HERE = Path(__file__).resolve().parent
OUT = HERE.parent / 'unreal/Content/Sfx'


def band(sound, low, high):
    """Keep what lies between two frequencies, with soft edges."""
    f = np.fft.rfftfreq(len(sound), 1 / RATE)
    keep = 1 / (1 + (low / np.maximum(f, 1)) ** 4) / (1 + (f / high) ** 4)
    return np.fft.irfft(np.fft.rfft(sound) * keep, len(sound))


def level(sound):
    return sound / np.sqrt(np.convolve(sound ** 2, np.ones(480) / 480, 'same')).max()


def recording(name, before=None):
    """From its first sound, or from this many seconds before its loudest."""
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(HERE / f'cuts/{name}.flac'), '-ac', '1', '-ar', str(RATE), '-f', 'f32le', '-'], capture_output=True, check=True).stdout
    sound = np.frombuffer(raw, '<f4').astype(float)
    if before is None:
        start = int(np.argmax(np.abs(sound) > .12 * np.abs(sound).max()))
    else:
        start = max(0, int(np.argmax(np.convolve(sound ** 2, np.ones(480), 'same'))) - int(before * RATE))
    return np.concatenate([sound[start:], np.zeros(RATE)])


def shape(sound, rise, hold, fall, seconds=.5, pitch=1):
    t = np.arange(int(seconds * RATE)) / RATE
    sound = np.interp(t * RATE * pitch, np.arange(len(sound)), sound)
    return level(sound * np.clip(t / rise, 0, 1) * np.exp(-np.maximum(0, t - hold) / fall))


def save(name, parts, loud, seconds):
    out = sum(sound * gain for sound, gain in parts)[:int(seconds * RATE)]
    out[-1440:] *= np.linspace(1, 0, 1440)
    out = level(out) * loud
    # Round the peaks, so that it never snaps.
    out = np.tanh(out / .8) * .8
    data = np.round(np.clip(out, -1, 1) * 32767).astype('<i2')
    with wave.open(str(OUT / f'{name}.wav'), 'wb') as file:
        file.setparams((1, 2, RATE, 0, 'NONE', ''))
        file.writeframes(data.tobytes())
    f = np.abs(np.fft.rfft(out, RATE)) ** 2
    parts = ' '.join(f'{10 * np.log10(f[a:b].sum() / f.sum() + 1e-9):.0f}' for a, b in ((0, 150), (150, 500), (500, 2000), (2000, 6000), (6000, 24000)))
    print(f'{name}: {len(data) / RATE:.2f} s, peak {np.abs(out).max():.2f}, loudest at {1000 * np.argmax(np.convolve(out ** 2, np.ones(480), "same")) / RATE:.0f} ms, bands {parts} dB')


def main():
    knock, crisp, fruit, quick, silk, air, pair = (recording(n) for n in ('knock', 'crisp', 'fruit', 'quick', 'silk', 'air', 'pair'))
    silk, pair = recording('silk', .018), recording('pair', .02)
    quick = band(quick, 350, 12000)
    # The headset's speakers fade below about 150 Hz, so the knock sits just above that.
    body = band(knock, 110, 900)
    edges = [(crisp, 1.0), (fruit, 1.0), (quick, 1.0), (silk, 1.05)]
    for i, (edge, pitch) in enumerate(edges):
        cut = shape(band(edge, 300, 9500), .003, .035, .035, pitch=pitch)
        other = shape(band(edges[(i + 1) % 4][0], 600, 9000), .006, .03, .03, pitch=.94)
        breath = shape(band(air, 900, 7500), .012, .03, .055, pitch=.92 + .05 * i)
        low = shape(body, .004, .02, .035, pitch=1 + .05 * i)
        save(f'Hit{i + 1}', ((cut, 1), (other, .35), (breath, .32), (low, .55)), .30, .24)
        save(f'Clean{i + 1}', ((cut, 1), (other, .5), (shape(band(air, 900, 8500), .012, .05, .08, pitch=.95 + .05 * i), .5), (low, .7)), .34, .32)
        if i < 2:
            wide = shape(band(pair, 300, 9000), .003, .06, .06, pitch=.95 + .06 * i)
            deep = shape(band(knock, 70, 600), .004, .05, .07, pitch=.74)
            save(f'Double{i + 1}', ((wide, .8), (cut, .7), (breath, .4), (deep, .75)), .38, .42)


main()
