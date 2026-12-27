"""Build the layers of a cut. The game plays them together: Crack, Punch, Cut and Shards.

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
    # The headset's speakers fade below about 150 Hz, so the weight of a hit has to
    # come from 150 to 500 Hz. The lowest part is there for headphones.
    def drive(sound, amount):
        return np.tanh(sound * amount) / np.tanh(amount)

    def fades(t, *parts):
        return sum(level * np.exp(-t * fade) for level, fade in parts)

    # Contact: a few milliseconds of hard, bright noise and a woody knock.
    t = np.arange(int(.09 * RATE)) / RATE
    knock = np.sin(2 * np.pi * 1150 * t) * np.exp(-t * 170) + .7 * np.sin(2 * np.pi * 1870 * t) * np.exp(-t * 230)
    save('Crack', 1.5 * band(noise.normal(size=len(t)), 1800, 9000) * np.exp(-t * 210) + 1.3 * knock, .95)
    # The body: a falling drum driven into overtones, with a second hit just behind it.
    low, t = sweep(.42, 330, 62, 30)
    body, _ = sweep(.42, 620, 185, 38)
    snap = band(noise.normal(size=len(t)), 260, 1500)
    snap /= np.abs(snap).max()
    late = np.roll(snap * np.exp(-t * 60), int(.011 * RATE))
    save('Punch', drive(1.5 * low * fades(t, (1, 12), (.5, 40)) + 1.25 * body * np.exp(-t * 19) + .8 * snap * np.exp(-t * 75) + .5 * late, 2.2), .97)
    # The blade going through: noise that sweeps down, over a ringing edge.
    for name, tone in (('Cut1', 1), ('Cut2', .84), ('Cut3', 1.19)):
        t = np.arange(int(.3 * RATE)) / RATE
        hiss = slash(t, 900 * tone, 5200 * tone, 26)
        edge = sum(level * np.sin(2 * np.pi * hz * tone * t + 2.2 * np.sin(2 * np.pi * 61 * t)) for hz, level in ((740, 1), (1187, .7), (1973, .45)))
        save(name, 1.1 * hiss * np.minimum(1, t * 260) + .33 * edge * np.exp(-t * 21), .9)
    # What falls away: a scatter of small glassy pieces.
    t = np.arange(int(.55 * RATE)) / RATE
    glass = np.zeros(len(t))
    for start in np.sort(noise.uniform(.02, .34, 26)):
        first = int(start * RATE)
        piece = t[:len(t) - first]
        hz = noise.uniform(1900, 6200)
        glass[first:] += noise.uniform(.3, 1) * (1 - start * 1.8) * (np.sin(2 * np.pi * hz * piece) + .5 * np.sin(2 * np.pi * hz * 1.51 * piece)) * np.exp(-piece * noise.uniform(35, 80))
    save('Shards', .8 * glass, .7)
    # Rung over a perfect cut: a warm open chord.
    t = np.arange(int(.6 * RATE)) / RATE
    ring = sum(level * np.sin(2 * np.pi * hz * t) * np.exp(-t * fade) for hz, level, fade in ((220, 1, 7), (330, .8, 8), (440, .6, 10), (660, .35, 13), (880, .2, 16)))
    save('Perfect', ring, .7)
    # Both sabers: a cannon with a long tail.
    low, t = sweep(1.0, 260, 43, 13)
    body, _ = sweep(1.0, 520, 128, 20)
    rumble = band(noise.normal(size=len(t)), 90, 520)
    rumble /= np.abs(rumble).max()
    save('Double', drive(1.6 * low * np.exp(-t * 4.6) + 1.2 * body * np.exp(-t * 8) + .9 * rumble * fades(t, (1, 5.5), (.8, 40)) + .5 * slash(t, 500, 3800, 24), 2.4), .97)
