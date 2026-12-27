"""Build the sounds of a cut from recordings of a real drum kit.

Each is a short, dry hit: the stick's contact and the thump of the drum, stopped
before it rings, under a quick slice. The recordings are from Virtuosity Drums by
Versilian Studios (CC0), https://github.com/sfzinstruments/virtuosity_drums

Run from the repository with: python tools/make-cuts.py FOLDER
where FOLDER holds these files from its Samples folder, all .flac:
  mid_kick_snon_vl4_rr1 to rr4, room_kick_snon_vl4_rr1 to rr4,
  mid_ltom_center_vl9 to vl12, mid_htom_center_vl9 to vl12 and
  mid_snareoff_center_vl9 to vl12
Needs numpy and ffmpeg.
"""
import subprocess
import sys
import wave
from pathlib import Path

import numpy as np

RATE = 48000
OUT = Path(__file__).resolve().parent.parent / 'unreal/Content/Sfx'
noise = np.random.default_rng(7)


def band(sound, low, high):
    """Keep what lies between two frequencies, with soft edges."""
    f = np.fft.rfftfreq(len(sound), 1 / RATE)
    keep = 1 / (1 + (low / np.maximum(f, 1)) ** 4) / (1 + (f / high) ** 4)
    return np.fft.irfft(np.fft.rfft(sound) * keep, len(sound))


def level(sound):
    return sound / np.abs(sound).max()


def drum(folder, name, seconds=.5, pitch=1):
    """A recording in mono, from the moment the stick lands."""
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(folder / f'{name}.flac'), '-ac', '1', '-ar', str(RATE), '-f', 'f32le', '-'],
                         capture_output=True, check=True).stdout
    sound = level(np.frombuffer(raw, '<f4').astype(float))
    start = max(0, int(np.argmax(np.abs(sound) > .06)) - 30)
    at = start + np.arange(int(seconds * RATE)) * pitch
    return level(np.interp(at, np.arange(len(sound)), sound, right=0))


def stop(sound, hold, fade):
    """A hand on the skin: let it sound for a moment, then damp it."""
    t = np.arange(len(sound)) / RATE
    return sound * np.exp(-np.maximum(0, t - hold) / fade)


def slice_(stick, seconds, high):
    """The blade: the bright edge of a stick on a drum, and a breath of air that falls in pitch."""
    t = np.arange(int(seconds * RATE)) / RATE
    edge = level(band(stick[:len(t)], 1500, 9000)) * np.exp(-t / .016)
    air = noise.normal(size=len(t))
    swish = level(band(air, high * .55, high * 1.3)) * np.exp(-((t - .010) / .013) ** 2) + .7 * level(band(air, high * .25, high * .7)) * np.exp(-((t - .030) / .020) ** 2)
    return edge + .5 * swish


def mix(*parts):
    out = np.zeros(max(len(sound) for sound, _ in parts))
    for sound, gain in parts:
        out[:len(sound)] += sound * gain
    return out


def save(name, sound, peak, seconds):
    sound = np.tanh(1.3 * level(sound[:int(seconds * RATE)]))
    sound[:12] *= np.linspace(0, 1, 12)
    sound[-960:] *= np.linspace(1, 0, 960)
    data = np.round(level(sound) * peak * 32767).astype('<i2')
    with wave.open(str(OUT / f'{name}.wav'), 'wb') as file:
        file.setnchannels(1)
        file.setsampwidth(2)
        file.setframerate(RATE)
        file.writeframes(data.tobytes())
    print(f'{name}: {len(data) / RATE:.2f} s, peak at {1000 * np.abs(data.astype(int)).argmax() / RATE:.0f} ms')


def main():
    folder = Path(sys.argv[1])
    for i in range(4):
        kick = drum(folder, f'mid_kick_snon_vl4_rr{i + 1}')
        room = drum(folder, f'room_kick_snon_vl4_rr{i + 1}')
        low = drum(folder, f'mid_ltom_center_vl{i + 9}')
        high = drum(folder, f'mid_htom_center_vl{i + 9}')
        stick = drum(folder, f'mid_snareoff_center_vl{i + 9}')
        edge = slice_(stick, .1, 5200 * (1, .88, 1.12, .95)[i])
        # The headset's speakers fade below about 150 Hz, so the toms carry the thump there.
        thump = mix((stop(kick, .02, .035), .8), (stop(low, .02, .035), .9), (stop(high, .01, .018), .45))
        save(f'Hit{i + 1}', mix((thump, 1), (edge, 2.2)), .9, .2)
        full = mix((stop(kick, .03, .05), 1), (stop(low, .03, .05), 1), (stop(high, .015, .03), .6), (stop(room, .02, .05), .35))
        save(f'Clean{i + 1}', mix((full, 1), (edge, 2.6)), .97, .28)
        if i < 2:
            floor = drum(folder, f'mid_ltom_center_vl{i + 11}', pitch=.8)
            both = mix((stop(kick, .05, .07), 1), (stop(floor, .05, .08), 1.1), (stop(high, .02, .03), .5), (stop(room, .06, .10), .8))
            save(f'Double{i + 1}', mix((both, 1), (edge, 2.0)), .97, .45)


main()
