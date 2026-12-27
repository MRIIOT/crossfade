# Jigga

Jigga is a VR rhythm game for Meta Quest, as a native Unreal app and as a WebXR game for Quest Browser. Swing through the colored cubes as they reach the four corner guides. The audio clock drives their travel, scoring windows and arena pulses.

## Play

From this folder, use Node.js 22.12 or later and install dependencies with `npm.cmd ci`. Then choose a launch method.

| Device | Command | Where to play |
| --- | --- | --- |
| Quest, native app | `npm.cmd run apk -- -Install` | [Installed APK, no PC needed](docs/quest.md#install-the-apk) |
| Quest on Windows | `npm.cmd run quest` | [Quest Browser over USB](docs/quest.md) |
| Computer | `npm.cmd run dev` | Open the address printed by Vite |
| Standalone web hosting | `npm.cmd run build` | Serve the contents of `dist` over HTTPS and choose an audio file on the device |

The Quest helper starts its own local server on port 5173. Start it with that port free. Keep your boundary clear, wear the controller straps and route the USB cable away from your arms.

1. Select a track, choose dual sabers or a solo hand, and select Easy, Normal or Hard.
2. In Quest Browser, select **Enter VR** and allow the immersive session. Look straight ahead as the scene opens. Bring the selected controllers into view and pull a trigger to begin.
3. Swing through the cube on the beat. The left blade is orange and the right is cyan. Each blade cuts only cubes of its own color. A stationary blade earns no points.
4. Press **A** or **X** to pause. Pull a trigger to resume or replay. **B** or **Y** returns to the song picker from the paused, ready or results screen. Tracking loss also pauses the song.

On a flat screen, choose **Play** and swipe the pointer or a finger across each target. You do not need to hold a button. Use **Esc** to pause. With one pointer, paired cuts become a single target.

## Songs and scoring

Place local audio in `og_sounds` and reopen the track picker. The Vite development and preview servers scan that folder on demand. The picker also accepts files from your device, which stay in the current tab. Six-second clips work, and the minimum is five seconds. The game analyzes each selected file in memory. Start with MP3, M4A or WAV. Other supported extensions include AAC, FLAC, OGG, Opus, WebM and MP4. Playback depends on browser codecs. For local library files, an optional FFmpeg installation on the PC can convert unsupported codecs to MP3 on demand.

The static build excludes the local library. It includes a one-minute metronome training mode. No music uploads or accounts are required.

The detector measures sudden rises across the spectrum and picks the tempo whose half and quarter beats also pulse. Kick and snare patterns separate beats from offbeats. Swung and triplet songs get matching offbeat cubes, and the grid follows small drifts and tempo changes. It targets 80–160 beats per minute and may use half or double time. Quiet or rhythmically ambiguous passages can give imperfect results. Audio with no measurable pulse gets a 120 BPM grid. If hardware latency puts the cubes ahead of the sound, increase **Settings → Beat delay**.

| Difficulty | Patterns |
| --- | --- |
| Easy | Short reaches and extra beats between cubes |
| Normal | Alternating swings and occasional paired targets with two controllers |
| Hard | Quicker combinations, offbeats and pairs |

A hit within 60 ms earns 100 points, within 110 ms earns 75, and within 160 ms earns 50. The multiplier increases every eight hits up to 4×. A miss resets the streak. Accuracy counts hits divided by judged targets.

## Verification

- `npm.cmd test` runs the chart, tempo, groove and collision tests. The groove tests use synthetic songs with known beat times.
- With a local server on 127.0.0.1:5173 and Chrome installed, run `node tools/check.mjs` and `node tools/check-vr.mjs`. The latter supplies simulated stereo frames and controller poses. Screenshots go to `artifacts`.
- Check comfort, aim angle, audio delay, controller rumble and sustained frame rate on a physical headset.
