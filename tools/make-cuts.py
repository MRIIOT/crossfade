"""Build the sounds of a cut from the recordings in tools/cuts.

Each cut plays two things at once. One is a slice: a soft edge and a breath of air, with
no pitch of its own. The recordings for it were made with ElevenLabs. The other is a note,
which the game picks to suit the song: a warm pluck, or a brighter bell for a perfect cut.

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


def notes():
    """One note in every six, in tune with A at 440 Hz. The game bends them to the rest."""
    for key in range(50, 87, 6):
        pitch = 440 * 2 ** ((key - 69) / 12)
        for name, seconds, loud, partials in (
            # How high each part is, how strong, and how many seconds it rings.
            ('Pluck', .75, .34, ((1, 1, .2), (2, .4, .13), (3, .16, .07), (4, .1, .045), (6, .04, .025))),
            ('Bell', 1.1, .36, ((1, 1, .3), (2, .55, .24), (3, .14, .1), (4, .24, .14), (8, .06, .05)))):
            t = np.arange(int(seconds * RATE)) / RATE
            # Low notes ring for longer, as strings do.
            ring = 2 ** ((68 - key) / 36)
            sound = sum(np.sin(2 * np.pi * pitch * part * t) * strong * np.exp(-t / (fall * ring)) for part, strong, fall in partials if pitch * part < 9000)
            save(f'{name}{key}', ((level(sound * np.sin(np.pi / 2 * np.clip(t / .005, 0, 1)) ** 2), 1),), loud, seconds)


def main():
    knock, crisp, fruit, quick, silk, air, pair = (recording(n) for n in ('knock', 'crisp', 'fruit', 'quick', 'silk', 'air', 'pair'))
    silk, pair = recording('silk', .018), recording('pair', .02)
    quick = band(quick, 350, 12000)
    body = band(knock, 300, 1100)
    edges = [(crisp, .86), (fruit, .88), (quick, .84), (silk, .9)]
    for i, (edge, pitch) in enumerate(edges):
        cut = shape(band(edge, 280, 5600), .004, .03, .035, pitch=pitch)
        other = shape(band(edges[(i + 1) % 4][0], 400, 3400), .007, .03, .03, pitch=.8)
        breath = shape(band(air, 700, 5600), .014, .03, .055, pitch=.78 + .04 * i)
        knocked = shape(body, .004, .02, .04, pitch=.92 + .05 * i)
        save(f'Hit{i + 1}', ((cut, .8), (other, .28), (breath, .24), (knocked, .2)), .15, .2)
        save(f'Clean{i + 1}', ((cut, .85), (other, .36), (shape(band(air, 700, 5000), .012, .05, .08, pitch=.8 + .04 * i), .26), (knocked, .2)), .17, .26)
        if i < 2:
            wide = shape(band(pair, 280, 5600), .004, .06, .06, pitch=.85 + .05 * i)
            save(f'Double{i + 1}', ((wide, .62), (cut, .6), (breath, .2), (knocked, .2)), .2, .3)
    notes()


main()
