# Jigga

[![Watch the Jigga trailer on Quest 3](docs/jigga-trailer.jpg)](docs/JIGGA-Trailer.mp4)

**[▶ Watch the 30-second trailer](docs/JIGGA-Trailer.mp4)** · [Download the MP4](https://github.com/MRIIOT/jigga/releases/download/1.0.0/JIGGA-Trailer.mp4) · [Get Jigga 1.1.0 for Quest](https://github.com/MRIIOT/jigga/releases/tag/1.1.0)

Recorded on Quest 3 using the automated Hard demo. The music and game effects were mixed in after capture.

Jigga is a VR rhythm game for Meta Quest, made with Unreal Engine 5.9. It plays your own music. Swing through the colored blocks as they reach the four corner guides. Each song's blocks follow its own drums and accents.

## Install on Quest

1. [Enable Developer Mode and connect your Quest over USB](docs/quest.md#set-up-the-headset). Allow USB debugging in the headset.
2. [Download Jigga-1.1.0-Quest.apk](https://github.com/MRIIOT/jigga/releases/download/1.1.0/Jigga-1.1.0-Quest.apk). From the download folder, run `adb install -r Jigga-1.1.0-Quest.apk`.
3. Open **Jigga** under **Unknown Sources**. The APK contains no songs. Select **+ Add Music** to start your library.

If you installed a development build, back up your saved songs and settings before uninstalling it. Android requires a matching signing key for an in-place update.

## Build from source

With Unreal Engine 5.9, its Android support, the Android SDK and NDK 27 installed, and a Quest in Developer Mode connected over USB:

```powershell
pwsh tools/build-native.ps1 -Install
```

For lyrics, the swear filter and karaoke, run `pwsh tools/get-models.ps1` (Windows) or `tools/get-models.sh` (Mac) once before building. It downloads about 170 MB. Without it, those options show **Missing** and everything else works.

[Build, install and add songs](docs/quest.md) covers headset setup and copying music.

If **Can I Get A** is missing after a fresh install, copy the starter track from this checkout. Skip this step if the song already appears in the library.

```powershell
adb shell mkdir -p /sdcard/Android/data/com.jigga.game/files/Music
adb push og_sounds/Can-I-Get-A.m4a /sdcard/Android/data/com.jigga.game/files/Music/
```

## Play

1. Open **Jigga** from the app library under **Unknown Sources**. Keep your boundary clear and wear the controller straps.
2. Point at a record and pull the trigger to preview it. The neon portrait moves to the beat. Cycle difficulty on the left and sabers on the right. Select **PLAY** to load the song and choose modifiers, then **PLAY** again to start.
3. Swing through each block on the beat, the way its arrow points. A block with a dot can be cut in any direction. The left blade is orange and the right is cyan, and each cuts only blocks of its own color. A stationary blade earns no points.

| Control | Action |
|---|---|
| Trigger | Select |
| Thumbstick | Scroll through the library. Push farther to scroll faster |
| A, X or the left Menu button | Pause and resume. A and X also select in menus |
| B or Y | Back out of search, cancel a transfer, pause during a song, or return to the library from pause or results |

Select **Quit** from the song list, pause or results screen to close the game.

### Reading the HUD

![Jigga gameplay with the score, combo dial and time remaining above the lanes](docs/menu/orbit/hud.jpg)

Your score is on the left and the time remaining is on the right. The vinyl dial in the middle shows your combo. Its ring fills toward the maximum 4× multiplier at 24 consecutive hits. The segmented meter beneath it shows energy when enabled.

### Dodging walls

The game checks the headset's position relative to where you recentered. For a side wall, move your head more than 14 cm (5½ in) toward the open lane. To duck, lower it more than 26 cm (10¼ in). Hold that position until the wall passes. Turning your head in place won't clear the wall. Contact breaks your combo and drains energy when enabled.

| Pause | Results |
|---|---|
| ![Pause controls](docs/menu/orbit/pause.jpg) | ![Score, accuracy, best combo and cut breakdown](docs/menu/orbit/results.jpg) |

### Difficulty and modifiers

| | Easy | Normal | Hard |
|---|---|---|---|
| Blocks per second, in a typical song | 2 to 2.5 | 2.6 to 3.2 | 3.6 to 4.5 |
| Rhythm | Eighth notes | Some sixteenths in slower songs | Sixteenths |
| Block speed | 4 m/s | 5 m/s | 6.5 m/s |
| Arrows | Up and down | Diagonals too | Every direction |
| A cut against the arrow | Half points | Doesn't count | Doesn't count |
| Walls and energy | Off | On | On |
| Bombs | Off | Off | On |

The modifiers screen can change any of these for the chosen difficulty:

| Modifier | On | Off |
|---|---|---|
| Arrows | Blocks show which way to cut | Every block has a dot, and any direction counts |
| Strict arrows | A cut against the arrow doesn't count. A wind-up through a block leaves 0.08 s longer for the real cut | It earns half points |
| Swing scoring | Timing, swing and centring earn points | Timing alone: 100, 75 or 50 points |
| Fast notes | Sixteenth notes, where there is time for them | Eighth notes only |
| Doubles | Both sabers on some of the biggest accents | One block at a time |
| Block speed | Slow, medium or fast: 4, 5 or 6.5 m/s | |
| Walls | Lean left or right, or duck, to keep your head out of them | No walls |
| Bombs | Touching one costs energy and your streak | No bombs |
| Energy | Misses, bombs and walls drain the meter under the combo dial. Each further miss in a row costs less, and hits refill it. The song ends when it is empty | Every song plays to its end |
| Trails | Long sounds join two blocks with a ribbon. Touch it with any part of the blade for extra points. A bead shows where the saber belongs, and its ring closes as you get near | Blocks only |
| The drop | Fewer blocks as the music builds, the lights go out, then both sabers and fireworks as it lands. If the lyrics are known, it lands where a chorus begins | Blocks follow the music as usual |
| Memory | Some phrases come back with only a glimpse of their blocks. Play them again from memory | Every block stays in sight |
| Bleeps | A `#!` block lands as each hidden swear word is cut. Slash it with both sabers for a bonus. Needs **Swear words** on and a learned song | Swear words are hidden without a block |

**Practice** plays a song at 80% or 60% speed without changing its pitch, or starts a quarter, half or three quarters of the way in. It lasts until you choose another song, and its scores aren't kept.

The game remembers your choices for each difficulty, and keeps a separate best score for each combination. **Reset** restores the usual ones.

Settings, World & colors, shows a picture of each world. Pick one to play every song there, or Random for a different one each time.

The world follows the song: darker and slower in calm parts, brighter and faster in loud ones. It holds back most for the song's biggest moment, which lights up everything once. A streak adds to that.

With swing scoring, each cut earns up to 100 points: 40 for timing, 40 for the swing and 20 for passing through the centre. Turn the blade 60 degrees on its way to the block for a full swing. A perfect cut has at least 85 points and lands within 60 ms of the beat. A great one has 65 and lands within 110 ms. Arrows allow 70 degrees either way. After two wrong swings in a row, that hand may cut in any direction for half points until it follows an arrow again, so one slip doesn't put every swing after it out of step. The multiplier increases every eight hits up to 4×. A miss resets the streak. Accuracy counts hits divided by judged blocks.

## Songs

**Can I Get A** stays pinned first. Choose **+ Add Music**, type a song or artist on the controller keyboard, then select a cover to check its title, artist and duration. Choose **Save to Quest** for music you have permission to download. **Back to results** keeps your search. New downloads and recently played tracks move to the front after the pinned song.

**All songs** opens the whole library, sorted by last played, date added, title, artist or genre. **Artist** and **Genre** also list each group on the left; select one to see only its songs. The thumbstick turns pages. Your choice also orders the records on the main menu. Artists come from the song's name. For genres, the game sends each song's artist and title to Apple's public song search once, while the menu is open.

| Search | Save to Quest |
|---|---|
| ![Search results and keyboard](docs/menu/orbit/search.jpg) | ![Selected song with cover and save button](docs/menu/orbit/ready-to-download.jpg) |

Songs must be at least five seconds long. The headset can load MP3, M4A, MP4, AAC, WAV, FLAC, OGG, Opus and WebM files, depending on its codecs. **Pulse training** is a one-minute practice track that needs no music.

The game finds the beat of new songs while the menu is open, or when you first load one, and saves it. After that a song only needs its first few seconds decoded before it can start. It also finds where the music itself starts and stops, and leaves out 4 to 60 seconds of talking or silence at either end, as music videos often have. It targets 80–160 beats per minute, may use half or double time, and follows swing and small tempo changes. Quiet or rhythmically ambiguous music can give imperfect results. The game corrects for the headset's own audio delay. With Bluetooth headphones, raise **Beat delay** if blocks arrive before the sound.

If one song's blocks feel off, play it, turn to **Practice** on the modifiers screen and select **Tap the beat**. Pull the trigger on 16 beats. The game moves the blocks onto your beat or corrects the tempo, then ticks along so you can hear whether it is right. It remembers this for the song. **Automatic** goes back to the beat it found.

## Lyrics, swear filter and karaoke

Open **Settings**, then **Voice & words**. Each model unlocks the options beside it, and all the listening is done on the headset.

| Model | Choices | Unlocks |
|---|---|---|
| Word model | Off, Fast (Whisper tiny) or Accurate (Whisper base) | **Lyrics** and **Swear words** |
| Voice model | Off or Spleeter | **Karaoke**, and cutting only the voice from swear words |

- **Lyrics** shows the words as you play, with the current one lit up. While the menu is open, the game sends each song's artist and title to [LRCLIB](https://lrclib.net), a free collection of timed lyrics, once. It then moves the lyrics it finds to match your recording, using the words it hears and, for other languages, when the voice comes in. If none fit your recording, it shows none. If nothing is published for a song, it shows the words it heard, and mishears some, especially in rap.
- **Swear words** can **Cut voice**, which keeps the music going, or **Mute** everything for a moment. It uses the words it hears and the published lyrics, if they fit. Some get through: in tests on three songs, 9 of 29 could still be made out after cutting the voice and 4 after muting. Don't rely on it to make a song safe for children. Once a song is learned, its preview has the voice cut from those words too.
- **Karaoke** takes the singer out of the whole song.

**Choruses.** Lines that come back together mark the chorus. The lights pulse with the beat while it lasts, at most two and a half times a second.

**Learning a song.** The first time you play a song with **Lyrics** or **Swear words** on, the game learns its words in the background and shows **LEARNING** beside the track. That play has no karaoke. With **Swear words** on, it starts once the game has listened to the first part, usually within several seconds, and swear words are muted as they are found, even if you chose **Cut voice**. Its lyrics fade in as soon as the first part of the song has been matched, usually well under a minute in. Songs that need the voice model, such as Spanish ones, can take longer. Leave early and it carries on from there next time. Once it shows **LEARNED**, everything you turned on works from the next play, without a wait. With **Lyrics** on, the game also learns songs while the menu is open, starting with the selected one, so that most have lyrics from the first play. Each word model learns for itself. **Fast**, **Spleeter** and **Cut voice** are on by default. Blocks always follow the original song.

**Relearning a song.** Select a song and choose **Relearn**, then confirm. This clears its words, its voice-cut preview and its beat, including a beat you tapped. The game finds the beat again right away and learns the words on the next play. Best scores stay.

## Sound effects

The sounds in `unreal/Content/Sfx` were made with ElevenLabs. To make one again, delete it or name it, and give the file that holds your API key: `python tools/make-sfx.py path/to/key.txt Bomb`. Keep the key out of Git. `keys/` is ignored.

The hits (`Hit`, `Clean` and `Double`) are mixed by `python tools/make-cuts.py` from the short recordings in `tools/cuts`, which were also made with ElevenLabs. The music on the results screen (`Win`, `Record` and `Lose`) comes from ElevenLabs Music, as a pair of files for left and right.

## Textures

`python tools/make-textures.py` paints `unreal/Art/Surface.png`: metal panels in red, rock in green and engraved lines in blue. `python tools/make-worlds.py` paints the walls, rooms, shops, signs and street of Neon City and the ice and snow of Aurora, the coral, sand and sunlight of Deep Reef, and the marble and carvings of Sky Temple (on a Mac, because it draws the letters with AppKit). Run `unreal/Scripts/make_content.py` in the editor afterwards. The worlds are laid out in `JiggaWorlds.cpp`, apart from the mountains of Nightfall in `JiggaMeshes.cpp`.

The deer, trees, sea animals, kelp, stones, doves and scooters are shaped by a Blender script, which writes `unreal/Content/Models/Models.bin`: `blender -b --factory-startup -P unreal/Scripts/make_models.py -- preview.png`. The picture shows every model. Name some after it to show only those.

[The running list](docs/roadmap.md) shows what is built and what might come next.

## Test

```powershell
pwsh tools/test-rhythm.ps1
```

This checks the beat and block code on a PC, without Unreal or a headset. [How blocks follow the song](docs/rhythm-analysis.md) explains the patterns and how to compare songs.

For an offline tour of the four screens, run the Windows development build with `-JiggaDemo -JiggaShots -JiggaScreens`. It uses sample search results and the training track. [Preview instructions](docs/quest.md#preview-the-orbit-screens) explain where to find the captures.

The speech and voice models are used under the MIT License. See [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).
