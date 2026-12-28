"""Create Crossfade's sound effects and short tunes with ElevenLabs, as 48 kHz mono WAV files.

python tools/make-sfx.py path/to/key.txt [name ...]
Without names, makes only the sounds that are missing. Needs numpy, and ffmpeg for tunes.
The key is only sent to ElevenLabs. Never commit it.
"""
import json
import subprocess
import sys
import time
import urllib.error
import urllib.request
import wave
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

OUT = Path(__file__).resolve().parent.parent / 'unreal/Content/Sfx'
STYLE = 'Neon retro-futuristic synthwave game sound effect, clean, dry, isolated, no music, no voice. '
# Name: (seconds to ask for, seconds to keep, peak level, description)
SOUNDS = {
    # Menus
    'Hover': (0.5, 0.09, .35, 'Tiny soft glassy digital tick, a very short UI hover blip'),
    'Select': (0.5, 0.28, .6, 'Short crisp synth UI click with a bright neon ping, confirm button'),
    'On': (0.5, 0.35, .6, 'Quick rising two-note electric switch turning on, bright synth'),
    'Off': (0.5, 0.35, .55, 'Quick falling two-note electric switch powering off, soft synth'),
    'Dial': (0.5, 0.22, .55, 'One mechanical rotary dial click with a subtle synth tone'),
    'Back': (0.5, 0.3, .55, 'Short soft reverse whoosh with a low synth blip, UI go back'),
    'Open': (0.7, 0.6, .5, 'Smooth airy synth swoosh, holographic panel opening'),
    'Play': (1.2, 1.1, .75, 'Powerful energy surge, laser sword igniting with a rising synth chord, game start'),
    'Ready': (0.8, 0.8, .5, 'Gentle two-note crystalline synth chime, loading complete'),
    'Saved': (1.0, 1.0, .6, 'Cheerful short sparkling synth arpeggio, item collected'),
    'Delete': (0.6, 0.5, .6, 'Short digital dissolve, glitchy crumble falling in pitch'),
    'Error': (0.5, 0.4, .55, 'Short low double buzz, soft digital error tone'),
    # In a song. make-cuts.py makes the sounds of a cut
    'Wrong': (0.5, 0.25, .6, 'Short dull metallic clank, energy blade bouncing off a shield'),
    'Miss': (0.5, 0.3, .55, 'Short soft low muffled whoosh and thud, a missed target'),
    'Bomb': (1.2, 1.1, .9, 'Punchy electric explosion with deep bass impact and crackling sparks'),
    'Wall': (0.8, 0.7, .8, 'Heavy electric force field zap and low hum, hitting an energy barrier'),
    'Trail': (2.0, 2.0, .45, 'Steady continuous humming energy beam, constant tone and volume, seamless loop'),
    'Censor': (0.6, 0.55, .8, 'Classic television censor bleep, one steady pure high sine tone, instant attack and sharp stop'),
    'Crackle': (1.0, 0.9, .4, 'Unstable electric static crackle, radio interference approaching, tense'),
    'Glitch': (0.7, 0.6, .7, 'Harsh digital glitch, broken data stutter collapsing into static, failure'),
    'Held': (0.7, 0.6, .55, 'Short bright rising synth shimmer, success'),
    'Boost': (0.6, 0.55, .5, 'Quick rising power-up synth sweep'),
    'Build': (3.0, 3.0, .7, 'Tense synth riser, white noise sweep steadily rising in pitch and volume to a peak'),
    'Drop': (2.0, 1.9, .95, 'Massive cinematic bass drop impact, deep sub boom with a bright shockwave'),
    'Low': (0.8, 0.7, .5, 'Two low pulsing synth warning beeps, energy running low'),
    # Between songs
    'Pause': (0.6, 0.5, .55, 'Synth tape slowing to a stop, falling pitch, short'),
    'Resume': (0.6, 0.5, .55, 'Synth tape spinning up to speed, rising pitch, short'),
}
SYNTHWAVE = 'Instrumental 1980s synthwave {} for a video game results screen. No vocals. Starts instantly on the downbeat with no intro. '
# Name: (seconds, loudness, description). Each becomes a stereo pair of files, NameL and NameR.
MUSIC = {
    'Win': (16, .17, SYNTHWAVE.format('victory music') + '124 BPM, major key. Catchy soaring lead synth melody, warm analog arpeggios, driving synth bass, punchy gated drums with claps, lush pads. Triumphant and joyful. Ends on a big held major chord.'),
    'Record': (20, .18, SYNTHWAVE.format('new high score celebration') + 'Opens with a crash. 128 BPM, major key. Euphoric layered melody, octave bass, full drums, tom fills, sparkling arpeggios, key lift near the end, enormous final chord.'),
    'Lose': (10, .15, SYNTHWAVE.format('game over music') + '90 BPM, minor key, wistful short synth melody, soft bass and slow gated drums, encouraging, winding down to a gentle final chord.'),
}
RATE = 48000


def fetch(key, text, seconds):
    body = json.dumps({'text': STYLE + text, 'duration_seconds': seconds, 'prompt_influence': .6}).encode()
    request = urllib.request.Request('https://api.elevenlabs.io/v1/sound-generation?output_format=pcm_48000', body,
                                     {'xi-api-key': key, 'Content-Type': 'application/json', 'User-Agent': 'sfx-tool'})
    for attempt in range(4):
        try:
            with urllib.request.urlopen(request, timeout=90) as reply:
                sound = np.frombuffer(reply.read(), '<i2').astype(np.float32) / 32768
                # It may answer in stereo.
                return sound if len(sound) < 1.5 * seconds * RATE else sound[:len(sound) // 2 * 2].reshape(-1, 2).mean(1)
        except urllib.error.HTTPError as error:
            if error.code != 429 or attempt == 3:
                raise RuntimeError(f'HTTP {error.code}: {error.read()[:300].decode(errors="replace")}')
            time.sleep(3 * (attempt + 1))


def finish(name, sound, keep, peak):
    level = np.abs(sound).max()
    if level < .003:
        raise RuntimeError('silent')
    # Start on the attack, so that a cut is heard as it happens.
    if name != 'Build':
        first = int(np.argmax(np.abs(sound) > level * .12))
        sound = sound[max(0, first - 48):]
    sound = sound[:int(keep * RATE)].copy()
    if name == 'Trail':
        # Blend the end into the start, so that it can loop.
        n = RATE // 4
        ramp = np.sqrt(np.linspace(0, 1, n, dtype=np.float32))
        sound[:n] = sound[:n] * ramp + sound[-n:] * ramp[::-1]
        sound = sound[:-n]
    else:
        n = int(len(sound) * (.03 if name == 'Build' else .4))
        sound[-n:] *= np.linspace(1, 0, n, dtype=np.float32) ** 1.5
        sound[:24] *= np.linspace(0, 1, 24, dtype=np.float32)
    return sound * (peak / np.abs(sound).max())


def compose(key, name):
    seconds, _, text = MUSIC[name]
    body = json.dumps({'prompt': text, 'music_length_ms': seconds * 1000, 'force_instrumental': True}).encode()
    request = urllib.request.Request('https://api.elevenlabs.io/v1/music?output_format=mp3_44100_192', body, {'xi-api-key': key, 'Content-Type': 'application/json', 'User-Agent': 'sfx-tool'})
    try:
        with urllib.request.urlopen(request, timeout=180) as reply:
            return master(name, reply.read())
    except urllib.error.HTTPError as error:
        return f'{name}: FAILED, HTTP {error.code}'


def master(name, mp3):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', '-', '-ac', '2', '-ar', str(RATE), '-f', 'f32le', '-'], input=mp3, capture_output=True, check=True).stdout
    sound = np.frombuffer(raw, '<f4').reshape(-1, 2).astype(float)
    # From the first note until the last has rung out.
    heard = np.flatnonzero(np.abs(sound).max(1) > .02)
    sound = sound[max(0, heard[0] - 48):heard[-1]].copy()
    sound[-RATE // 2:] *= np.linspace(1, 0, RATE // 2)[:, None]
    sound = np.tanh(sound * MUSIC[name][1] / np.sqrt((sound ** 2).mean()) / .9) * .9
    for c in range(2):
        with wave.open(str(OUT / f'{name}{"LR"[c]}.wav'), 'wb') as out:
            out.setparams((1, 2, RATE, 0, 'NONE', ''))
            out.writeframes((sound[:, c] * 32767).astype('<i2').tobytes())
    return f'{name}: {len(sound) / RATE:.1f} s, peak {np.abs(sound).max():.2f}'


def make(key, name):
    if name in MUSIC:
        return compose(key, name)
    seconds, keep, peak, text = SOUNDS[name]
    try:
        sound = finish(name, fetch(key, text, seconds), keep, peak)
    except RuntimeError as error:
        return f'{name}: FAILED, {error}'
    with wave.open(str(OUT / f'{name}.wav'), 'wb') as out:
        out.setparams((1, 2, RATE, 0, 'NONE', ''))
        out.writeframes((sound * 32767).astype('<i2').tobytes())
    third = max(1, len(sound) // 3)
    parts = ' '.join(f'{np.sqrt(np.mean(sound[i * third:(i + 1) * third] ** 2)):.2f}' for i in range(3))
    return f'{name}: {len(sound) / RATE:.2f} s, loudness by thirds {parts}, peak at {np.argmax(np.abs(sound)) / RATE * 1000:.0f} ms'


if __name__ == '__main__':
    key = Path(sys.argv[1]).read_text().strip()
    OUT.mkdir(parents=True, exist_ok=True)
    names = sys.argv[2:] or [n for n in SOUNDS if not (OUT / f'{n}.wav').exists()] + [n for n in MUSIC if not (OUT / f'{n}L.wav').exists()]
    with ThreadPoolExecutor(2) as pool:
        results = list(pool.map(lambda n: make(key, n), names))
    print('\n'.join(results))
    sys.exit(any('FAILED' in r for r in results))
