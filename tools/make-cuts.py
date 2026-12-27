"""Build the sounds of a cut: a deep thump under a short slice.

Run from the repository with: python tools/make-cuts.py
Needs numpy.
"""
import wave
from pathlib import Path

import numpy as np

RATE = 48000
OUT = Path(__file__).resolve().parent.parent / 'unreal/Content/Sfx'
noise = np.random.default_rng(7)


def sweep(seconds, high, low, fall):
    """A drum's falling tone."""
    t = np.arange(int(seconds * RATE)) / RATE
    return np.sin(2 * np.pi * np.cumsum(low + (high - low) * np.exp(-t * fall)) / RATE), t


def band(sound, low, high):
    """Keep what lies between two frequencies, with soft edges."""
    f = np.fft.rfftfreq(len(sound), 1 / RATE)
    keep = 1 / (1 + (low / np.maximum(f, 1)) ** 4) / (1 + (f / high) ** 4)
    return np.fft.irfft(np.fft.rfft(sound) * keep, len(sound))


def slash(t, low, high, fade):
    """A blade through something solid: a burst of noise whose brightness falls."""
    bright = band(noise.normal(size=len(t)), low, high) * np.exp(-t * fade)
    dull = band(noise.normal(size=len(t)), low / 3, high / 4) * np.exp(-t * fade * .55)
    both = bright + 1.3 * dull
    return both / np.abs(both).max()


def save(name, sound, peak):
    sound = np.tanh(sound)
    ramp = np.ones(len(sound))
    ramp[:24] = np.linspace(0, 1, 24)
    ramp[-2400:] = np.linspace(1, 0, 2400) ** 1.5
    sound = sound * ramp
    sound *= peak / np.abs(sound).max()
    with wave.open(str(OUT / f'{name}.wav'), 'wb') as out:
        out.setparams((1, 2, RATE, 0, 'NONE', ''))
        out.writeframes((sound * 32767).astype('<i2').tobytes())
    print(f'{name}: {len(sound) / RATE:.2f} s, peak at {np.argmax(np.abs(sound)) / RATE * 1000:.0f} ms')


if __name__ == '__main__':
    # The headset's speakers fade below about 90 Hz, so each thump starts above
    # that and is driven hard enough to add overtones that they can play.
    for name, high, low, tone in (('Cut1', 260, 58, 1), ('Cut2', 235, 52, .85), ('Cut3', 290, 63, 1.15)):
        thump, t = sweep(.32, high, low, 34)
        punch, _ = sweep(.32, high * 2, low * 2, 45)
        save(name, 1.9 * thump * np.exp(-t * 11) + .55 * punch * np.exp(-t * 22) + .5 * slash(t, 700 * tone, 4200 * tone, 48), .92)
    # Rung over a perfect cut: a low, warm fifth rather than a high ping.
    t = np.arange(int(.5 * RATE)) / RATE
    ring = sum(level * np.sin(2 * np.pi * hz * t) * np.exp(-t * fade) for hz, level, fade in ((110, 1, 8), (165, .8, 9), (220, .5, 12), (440, .22, 16), (660, .1, 20)))
    save('Perfect', ring, .7)
    thump, t = sweep(.6, 190, 41, 17)
    punch, _ = sweep(.6, 330, 84, 26)
    save('Double', 2.4 * thump * np.exp(-t * 6) + .9 * punch * np.exp(-t * 9) + .3 * slash(t, 400, 2600, 30), .95)
