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
2. Point at a song and pull the trigger to preview it, or choose **+ Add Music** to search. Cycle difficulty on the left and sabers on the right. Select **PLAY** to analyze the song and start the level.
3. Swing through each block on the beat. The left blade is orange and the right is cyan, and each cuts only blocks of its own color. A stationary blade earns no points.

| Control | Action |
|---|---|
| Trigger | Select |
| A, X or the left Menu button | Pause and resume. A and X also select in menus |
| B or Y | Back out of search, cancel a transfer, pause during a song, or return to the library from pause or results |

Select **Quit** from the song list, pause or results screen to close the game.

| Difficulty | Blocks |
|---|---|
| Easy | The strongest accents, with time between them |
| Normal | More of the rhythm, and both sabers on some of the biggest accents |
| Hard | Quicker combinations, offbeats and more pairs |

A hit within 60 ms earns 100 points, within 110 ms earns 75, and within 160 ms earns 50. The multiplier increases every eight hits up to 4×. A miss resets the streak. Accuracy counts hits divided by judged blocks.

## Songs

Songs must be at least five seconds long. The headset can load MP3, M4A, MP4, AAC, WAV, FLAC, OGG, Opus and WebM files, depending on its codecs. **Pulse training** is a one-minute practice track that needs no music.

The game finds the beat when a song loads. It targets 80–160 beats per minute, may use half or double time, and follows swing and small tempo changes. Quiet or rhythmically ambiguous music can give imperfect results. The game corrects for the headset's own audio delay. With Bluetooth headphones, raise **Beat delay** if blocks arrive before the sound.

## Test

```powershell
pwsh tools/test-rhythm.ps1
```

This checks the beat and block code on a PC, without Unreal or a headset. [How blocks follow the song](docs/rhythm-analysis.md) explains the patterns and how to compare songs.
