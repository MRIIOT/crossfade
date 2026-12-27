# Jigga

Jigga is a VR rhythm game for Meta Quest, made with Unreal Engine 5.9. It plays your own music. Swing through the colored blocks as they reach the four corner guides. Each song's blocks follow its own drums and accents.

## Install

With Unreal Engine 5.9, its Android support, the Android SDK and NDK 27 installed, and a Quest in Developer Mode connected over USB:

```powershell
pwsh tools/build-native.ps1 -Install
```

[Build, install and add songs](docs/quest.md) covers headset setup and copying music.

## Play

1. Open **Jigga** from the app library under **Unknown Sources**. Keep your boundary clear and wear the controller straps.
2. Point at a song and pull the trigger to preview it, or choose **+ Add Music** to search. Cycle difficulty on the left and sabers on the right. Select **PLAY** to load the song and choose modifiers, then **PLAY** again to start.
3. Swing through each block on the beat, the way its arrow points. A block with a dot can be cut in any direction. The left blade is orange and the right is cyan, and each cuts only blocks of its own color. A stationary blade earns no points.

| Control | Action |
|---|---|
| Trigger | Select |
| A, X or the left Menu button | Pause and resume. A and X also select in menus |
| B or Y | Back out of search, cancel a transfer, pause during a song, or return to the library from pause or results |

Select **Quit** from the song list, pause or results screen to close the game.

| | Easy | Normal | Hard |
|---|---|---|---|
| Blocks per second, in a typical song | 2 to 2.6 | 2.6 to 3.4 | 3.8 to 4.8 |
| Rhythm | Eighth notes | Some sixteenths in slower songs | Sixteenths |
| Block speed | 4 m/s | 5 m/s | 6.5 m/s |
| Arrows | Up and down | Diagonals too | Every direction |
| A cut against the arrow | Half points | Doesn't count | Doesn't count |

The modifiers screen can change any of these for the chosen difficulty:

| Modifier | On | Off |
|---|---|---|
| Arrows | Blocks show which way to cut | Every block has a dot, and any direction counts |
| Strict arrows | A cut against the arrow doesn't count | It earns half points |
| Swing scoring | Timing, swing and centring earn points | Timing alone: 100, 75 or 50 points |
| Fast notes | Sixteenth notes, where there is time for them | Eighth notes only |
| Doubles | Both sabers on some of the biggest accents | One block at a time |
| Block speed | Slow, medium or fast: 4, 5 or 6.5 m/s | |

The game remembers your choices for each difficulty, and keeps a separate best score for each combination. **Reset** restores the usual ones.

With swing scoring, each cut earns up to 100 points: 40 for timing, 40 for the swing and 20 for passing through the centre. Turn the blade 60 degrees on its way to the block for a full swing. A perfect cut has at least 85 points and lands within 60 ms of the beat. A great one has 65 and lands within 110 ms. Arrows allow 65 degrees either way. The multiplier increases every eight hits up to 4×. A miss resets the streak. Accuracy counts hits divided by judged blocks.

## Songs

Songs must be at least five seconds long. The headset can load MP3, M4A, MP4, AAC, WAV, FLAC, OGG, Opus and WebM files, depending on its codecs. **Pulse training** is a one-minute practice track that needs no music.

The game finds the beat when a song loads. It targets 80–160 beats per minute, may use half or double time, and follows swing and small tempo changes. Quiet or rhythmically ambiguous music can give imperfect results. The game corrects for the headset's own audio delay. With Bluetooth headphones, raise **Beat delay** if blocks arrive before the sound.

## Test

```powershell
pwsh tools/test-rhythm.ps1
```

This checks the beat and block code on a PC, without Unreal or a headset. [How blocks follow the song](docs/rhythm-analysis.md) explains the patterns and how to compare songs.
