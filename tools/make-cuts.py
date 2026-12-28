"""Build the sounds of a cut from the recordings in tools/cuts.

There are three sets, and the player picks one in Settings. Slice is a swish of air over a low
thump, with no note of its own. Filter is a quiet edge, as the game sweeps a filter across
the song itself. Original has a drum under it. The recordings were made with ElevenLabs.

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
    # The headset's speakers fade below about 150 Hz. The weight sits just above that, and
    # an octave lower there is more for headphones.
    t = np.arange(RATE) / RATE

    def weight(pitch, fall):
        # A drum skin settles a little lower after it is struck.
        low = pitch * (1 + .35 * np.exp(-t / .018))
        turn = 2 * np.pi * np.cumsum(low) / RATE
        return level((np.sin(turn) + .45 * np.sin(turn / 2) + .22 * np.sin(2 * turn)) * np.clip(t / .004, 0, 1) * np.exp(-t / fall))[:RATE // 2]

    def thump(seed, fall):
        # Low noise has weight but no note, so it can't clash with a song.
        # Noise swells where it likes, so take a stretch that is loudest right on the beat.
        for take in range(1000):
            noise = band(np.random.default_rng(seed + 100 * take).standard_normal(RATE), 90, 165)
            hit = noise * np.clip(t / .005, 0, 1) * np.exp(-t / fall)
            if np.argmax(np.convolve(hit ** 2, np.ones(480), 'same')) < .016 * RATE: break
        return level(hit)[:RATE // 2]

    def swish(seed, high, low, fall):
        # Air parting around a blade: noise that falls from bright to dull, with no knock at its
        # start. The other sets begin with a snap, so this is what sets Slice apart.
        noise = np.random.default_rng(50 + seed).standard_normal(RATE)
        z, out = [0., 0.], np.zeros(RATE // 2)
        for n in range(len(out)):
            g = np.tan(np.pi * low * (high / low) ** np.exp(-n / RATE / .045) / RATE)
            a = 1 / (1 + g * (g + .7))
            v = noise[n] - z[1]
            mid = a * z[0] + g * a * v
            z = [2 * mid - z[0], 2 * (z[1] + g * a * z[0] + g * g * a * v) - z[1]]
            out[n] = mid
        at = t[:len(out)]
        return level(out * np.clip(at / .016, 0, 1) ** 1.5 * np.exp(-np.maximum(0, at - .03) / fall))

    body, drum = band(knock, 300, 1100), band(knock, 130, 1100)
    edges = [(crisp, .86), (fruit, .88), (quick, .84), (silk, .9)]
    for i, (edge, pitch) in enumerate(edges):
        cut = shape(band(edge, 280, 5600), .004, .03, .035, pitch=pitch)
        other = shape(band(edges[(i + 1) % 4][0], 400, 3400), .007, .03, .03, pitch=.8)
        breath = shape(band(air, 700, 5600), .014, .03, .055, pitch=.78 + .04 * i)
        knocked = shape(body, .004, .02, .04, pitch=.92 + .05 * i)
        # Slice: a swish of air over a low, dull thump.
        tone = 6800 * (1, .86, 1.12, .94)[i]
        save(f'SliceHit{i + 1}', ((swish(i, tone, 1700, .045), .8), (thump(i, .038), .62)), .25, .24)
        save(f'SliceClean{i + 1}', ((swish(i + 4, tone * 1.1, 1900, .075), .85), (thump(i, .055), .7)), .28, .34)
        # Original: a slice with a drum under it.
        beaten, low = shape(drum, .004, .02, .04, pitch=.92 + .05 * i), 182 * 2 ** ((0, 2, -1, 3)[i] / 12)
        save(f'DrumHit{i + 1}', ((cut, .8), (other, .28), (breath, .24), (beaten, .5), (weight(low, .055), .85)), .32, .26)
        save(f'DrumClean{i + 1}', ((cut, .85), (other, .36), (shape(band(air, 700, 5000), .012, .05, .08, pitch=.8 + .04 * i), .26), (beaten, .55), (weight(low, .08), 1)), .36, .36)
        # Filter: quiet edges, as the song itself makes the sound.
        save(f'Hit{i + 1}', ((cut, .8), (other, .28), (breath, .24), (knocked, .2)), .15, .2)
        save(f'Clean{i + 1}', ((cut, .85), (other, .36), (shape(band(air, 700, 5000), .012, .05, .08, pitch=.8 + .04 * i), .26), (knocked, .2)), .17, .26)
        if i < 2:
            wide = shape(band(pair, 280, 5600), .004, .06, .06, pitch=.85 + .05 * i)
            save(f'SliceDouble{i + 1}', ((swish(i + 8, 7600, 1300, .11), .85), (thump(8 + i, .09), .85)), .34, .46)
            save(f'DrumDouble{i + 1}', ((wide, .62), (cut, .6), (breath, .2), (beaten, .5), (weight(150 + 14 * i, .12), 1.1)), .40, .46)
            save(f'Double{i + 1}', ((wide, .62), (cut, .6), (breath, .2), (knocked, .2)), .2, .3)


def sample():
    """A few chords with the filter swept up and then down, for the Settings screen."""
    t = np.arange(int(1.1 * RATE)) / RATE
    chord = sum(2 * ((hz * t + turn) % 1) - 1 for turn, hz in enumerate((110, 164.8, 220, 261.6, 329.6, 440))) / 6
    chord *= .55 + .45 * np.exp(-(t % .275) / .09)
    z, out = [0., 0.], []
    for n, x in enumerate(chord):
        at = n / RATE % .55
        amount = min(1, at / .006) * max(0, 1 - max(0, at - .09) / .2)
        along = min(1, at / .28)
        g = np.tan(np.pi * 320 * (5200 / 320) ** (along if n / RATE < .55 else 1 - along) / RATE)
        a = 1 / (1 + g * (g + .45))
        v = x - z[1]
        mid = a * z[0] + g * a * v
        bass = z[1] + g * a * z[0] + g * g * a * v
        z = [2 * mid - z[0], 2 * bass - z[1]]
        out.append(x * (.45 - .27 * amount) + mid * 1.3 * amount)
    out = np.array(out) * np.clip(t / .01, 0, 1) * np.clip((1.1 - t) / .12, 0, 1)
    save('FilterTry', ((level(out), 1),), .3, 1.1)


main()
sample()
