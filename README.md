# CROSSFADE

[![Watch the CROSSFADE trailer](docs/crossfade-trailer.jpg)](docs/CROSSFADE-Trailer.mp4)

**[▶ Watch the trailer](docs/CROSSFADE-Trailer.mp4)** · [Browse the menus](docs/menu/orbit/library.jpg) · [Build for Quest](docs/quest.md)

CROSSFADE is a VR rhythm game for Meta Quest, made with Unreal Engine 5.9. It plays your own music. Swing through the colored blocks as they reach the four corner guides. Each song's blocks follow its own drums and accents.

## Install on Quest

1. [Enable Developer Mode and connect your Quest over USB](docs/quest.md#set-up-the-headset). Allow USB debugging in the headset.
2. Download the APK from the [latest release](https://github.com/MRIIOT/crossfade/releases/latest). From the download folder, run `adb install -r CROSSFADE-1.3.0-Quest.apk`. You can also [build it from source](#build-from-source).
3. Open **CROSSFADE** under **Unknown Sources**. The APK contains no songs. Select **+ Add Music** to start your library, or [drop songs from your PC](#songs).

**Upgrading from the previous name?** Android installs `com.crossfade.game` as a separate app. Your earlier install keeps its music and settings. [Copy your saved tracks](docs/quest.md#bring-your-library-across) before uninstalling it.

## Build from source

Install Unreal Engine 5.9 with Android support, the Android SDK and NDK 27. For lyrics, the swear filter and karaoke, run `pwsh tools/get-models.ps1` once before building. It downloads about 170 MB. Without it, those options show **Missing**.

With your headset connected, run this command from the repository root.

```powershell
pwsh tools/build-native.ps1 -Install
```

Omit `-Install` to build the APK in `unreal/Build/Quest` without connecting a headset. The script prints the full path.

For lyrics, the swear filter and karaoke, run `pwsh tools/get-models.ps1` (Windows) or `tools/get-models.sh` (Mac) once before building. It downloads about 170 MB. Without it, those options show **Missing** and everything else works.

[Build, install and add songs](docs/quest.md) covers headset setup and restoring saved downloads.

## Play

1. Open **CROSSFADE** from the app library under **Unknown Sources**. Keep your boundary clear and wear the controller straps.
2. Point at a record and pull the trigger to preview it. The equalizer around the CROSSFADE logo responds to the music playing. Cycle difficulty on the left and sabers on the right. Select **PLAY** to load the song and choose modifiers, then **PLAY** again to start.
3. Swing through each block on the beat, the way its arrow points. A block with a dot can be cut in any direction. The left blade is orange and the right is cyan, and each cuts only blocks of its own color. A stationary blade earns no points.

| Control | Action |
|---|---|
| Trigger | Select |
| Thumbstick | Scroll through the library. Push farther to scroll faster |
| A, X or the left Menu button | Pause and resume. A and X also select in menus |
| B or Y | Back out of search, cancel a transfer, open or close the tuning desk during a song, or return to the library from pause or results |

Open **Settings** from the song list, a song's own screen or a pause. Everything but **Voice & words** can change in the middle of a song. Those options are worked in as a song loads, so choose them before you play.

Select **Quit** from the song list, pause or results screen to close the game.

### Reading the HUD

![CROSSFADE gameplay with the score, combo dial and time remaining above the lanes](docs/menu/orbit/hud.jpg)

Your score is on the left and the time remaining is on the right. The vinyl dial in the middle shows your combo. Its ring fills toward the maximum 4× multiplier at 24 consecutive hits. The segmented meter beneath it shows energy when enabled.

### Dodging walls

The game checks the headset's position relative to where you recentered. For a side wall, move your head more than 14 cm (5½ in) toward the open lane. To duck, lower it more than 26 cm (10¼ in). Hold that position until the wall passes. Turning your head in place won't clear the wall. Contact breaks your combo and drains energy when enabled.

| Pause | Results |
|---|---|
| ![Pause controls](docs/menu/orbit/pause.jpg) | ![Score, accuracy, best combo and cut breakdown](docs/menu/orbit/results.jpg) |

### Difficulty and modifiers

| | Easy | Normal | Hard |
|---|---|---|---|
| Blocks per second, in a typical song | 1.7 to 2.4 | 2.2 to 3 | 2.9 to 3.4 |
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
| The drop | Fewer blocks as the music builds, the lights go out, then both sabers and a show from the world around you as it lands. If the lyrics are known, it lands where a chorus begins | Blocks follow the music as usual |
| Bleeps | A `#!` block lands as each hidden swear word is cut. Slash it with both sabers for a bonus. Needs **Swear words** on and a learned song | Swear words are hidden without a block |

**Practice** plays a song at 80% or 60% speed without changing its pitch, or starts a quarter, half or three quarters of the way in. It lasts until you choose another song, and its scores aren't kept.

The game remembers your choices for each difficulty, and keeps a separate best score for each combination. **Reset** restores the usual ones.

Settings, World & colors, shows a picture of each world. Pick one to play every song there, or Random for a different one each time.

The world follows the song: darker and slower in calm parts, brighter and faster in loud ones. It holds back most for the song's biggest moment, which lights up everything once.

A combo adds to that. At every 50 hits in a row the whole world turns a new color, and it fades back when the combo ends. **Settings > World & Colors > Combo world** decides how much happens:

| Combo world | What a combo does |
|---|---|
| Off | Nothing. The world follows only the song |
| Vibrant | New colors and a great sight overhead at each stage |
| Intense | All of that, with more speed and a show that keeps going to the beat |

At each stage the world dims for five seconds while something vast crosses the sky: great comets in Nightfall, a tunnel of neon arches in Neon City, a crown of light in Aurora, a whale in Deep Reef and a phoenix in Sky Temple. It is larger each time, up to 250 in a row, and stays at that size for every 50 after that.

The worlds also celebrate drops in their own way: comets in Nightfall, lasers and holograms in Neon City, curtains of light in Aurora, glowing jellyfish in Deep Reef and golden suns in Sky Temple.

With swing scoring, each cut earns up to 100 points: 40 for timing, 40 for the swing and 20 for passing through the centre. Turn the blade 60 degrees on its way to the block for a full swing. A perfect cut has at least 85 points and lands within 60 ms of the beat. A great one has 65 and lands within 110 ms. Arrows allow 70 degrees either way. After two wrong swings in a row, that hand may cut in any direction for half points until it follows an arrow again, so one slip doesn't put every swing after it out of step. The multiplier increases every eight hits up to 4×. A miss resets the streak. Accuracy counts hits divided by judged blocks.

## Songs

A fresh library shows **+ Add Music**. Select it, type a song or artist on the controller keyboard, then select a cover to check its title, artist and duration. Choose **Save to Quest** for music you have permission to download. **Back to results** keeps your search. To remove any song, select its record and confirm **Delete**.

**Drop songs from a PC or phone.** The main screen shows an address such as `http://192.168.1.42:8080`. Open it in a browser on the same Wi-Fi and drop your music files on the page. They appear in the song list by themselves, even while you play. Keep the game open until they are across. If the headset sleeps, sending carries on when the game is back. The page can add and list songs, not delete them, and anyone on your Wi-Fi can use it.

In **All songs**, choose **Recent** to put each new download or played song at the front. Previewing a song leaves the order unchanged. Other sort options are **Added**, **Title**, **Artist** and **Genre**. Select an artist or genre on the left to see its songs. The thumbstick turns pages. Your choice also orders the records on the main menu. Artists come from the song's name. For genres, the game sends each song's artist and title to Apple's public song search once, while the menu is open.

| Search | Save to Quest |
|---|---|
| ![Search results and keyboard](docs/menu/orbit/search.jpg) | ![Selected song with cover and save button](docs/menu/orbit/ready-to-download.jpg) |

Songs must be at least five seconds long. The Quest library lists saved downloads. The headset can decode MP3, M4A, MP4, AAC, WAV, FLAC, OGG, Opus and WebM files, depending on its codecs.

The game finds the beat of new songs while the menu is open, or when you first load one, and saves it. After that a song only needs its first few seconds decoded before it can start. It also finds where the music itself starts and stops, and leaves out 4 to 60 seconds of talking or silence at either end, as music videos often have. It targets 80–160 beats per minute, may use half or double time, and follows swing and small tempo changes. Quiet or rhythmically ambiguous music can give imperfect results. The game corrects for the headset's own audio delay. With Bluetooth headphones, raise **Beat delay** if blocks arrive before the sound.

If one song's blocks feel off, play it, turn to **Practice** on the modifiers screen and select **Tap the beat**. Pull the trigger on 16 beats. The game moves the blocks onto your beat or corrects the tempo, then ticks along so you can hear whether it is right. It remembers this for the song. **Automatic** goes back to the beat it found.

**Tuning while you play.** Press B or Y during a song to open the tuning desk. The song and its blocks carry on, and misses cost nothing while it is open. Point at a knob, hold the trigger and slide left or right. Press B or Y again to close it.

| Knob | What it changes |
|---|---|
| **Timing** | Blocks arrive sooner or later, in steps of 5 ms |
| **Blocks** | From half as many as usual to half as many again |
| **Offbeats** | Where blocks between beats fall. **Auto** follows the song, 50% is halfway and 67% is a full swing |
| **Count** | **Half** uses every second beat, for songs that feel slower than their tempo |
| **Follow** | **Sounds** puts blocks where something is played. **Beat** keeps a steady pulse |
| **Ticks** | Hear the beats or the blocks, only while the desk is open |

The strip above the knobs shows the sounds the game hears, the beats, each block and your own cuts, moving toward the white line. Hollow blocks have no clear sound. **Match my cuts** moves the blocks to where you have been cutting, and **Reset** returns to what the game worked out. Every song remembers its own knobs, apart from Ticks. Relearning a song keeps them.

## Lyrics, swear filter and karaoke

Open **Settings**, then **Voice & words**. Each model unlocks the options beside it, and all the listening is done on the headset.

| Model | Choices | Unlocks |
|---|---|---|
| Word model | Off, Fast (Whisper tiny) or Accurate (Whisper base) | **Lyrics** and **Swear words** |
| Voice model | Off or Spleeter | **Karaoke**, and cutting or reversing only the voice in swear words |

- **Lyrics** shows the words as you play, with the current one lit up. While the menu is open and **Lyrics** or **Swear words** is on, the game sends each song's artist and title to [LRCLIB](https://lrclib.net), a free collection of timed lyrics, once. It then moves the lyrics it finds to match your recording, using the words it hears and, for other languages, when the voice comes in. If none fit your recording, it shows none. If nothing is published for a song, it shows the words it heard, and mishears some, especially in rap.
- **Swear words** can **Cut voice**, which keeps the music going, **Mute** everything for a moment, or **Reverse** them. **Reverse** plays only the voice backwards when the voice model is on, and that whole moment of the song when it's off. **Cut voice** and **Reverse** leave the words on either side alone, so they're more likely than **Mute** to let part of a swear word through. It uses the words it hears and the published lyrics, if they fit. Some get through, because the model misses words in fast songs. Don't rely on it to make a song safe for children. Once a song is learned, its preview hides those words the same way.
- **Karaoke** takes the singer out of the whole song.

**Choruses.** Lines that come back together mark the chorus. The lights pulse with the beat while it lasts, at most two and a half times a second.

**Learning a song.** The first time you play a song with **Lyrics** or **Swear words** on, the game learns its words in the background and shows **LEARNING** beside the track. That play has no karaoke. It starts right away. With **Swear words** on, they are muted as the game finds them, even if you chose **Cut voice**, or played backwards along with the music if you chose **Reverse**, so the first several seconds may still have some. Its lyrics fade in as soon as the first part of the song has been matched, usually well under a minute in. Songs that need the voice model, such as Spanish ones, can take longer. Leave early and it carries on from there next time. Once it shows **LEARNED**, everything you turned on works from the next play, without a wait. With **Lyrics** or **Swear words** on, the game also learns songs while the menu is open, one at a time, starting with the selected one, so that most are ready before their first play. If a song's own title was heard as swearing, the game puts the title back and leaves it in. Published lyrics that fit the recording also correct swear words that were misheard, and add ones that were missed, even with **Lyrics** off. Each word model learns for itself. **Fast**, **Spleeter** and **Cut voice** are on by default. Blocks always follow the original song.

**Relearning a song.** Select a song and choose **Relearn**, then confirm. This clears its words, its clean preview and its beat, including a beat you tapped. The game finds the beat again right away, then learns the words while the menu is open or on the next play. Best scores stay.

## Sound effects

The sounds in `unreal/Content/Sfx` were made with ElevenLabs. To make one again, delete it or name it, and give the file that holds your API key: `python tools/make-sfx.py path/to/key.txt Bomb`. Keep the key out of Git. `keys/` is ignored.

The hits (`Hit`, `Clean` and `Double`) are mixed by `python tools/make-cuts.py` from the short recordings in `tools/cuts`, which were also made with ElevenLabs. The **Hit sound** dial in Settings picks what a cut sounds like:

- **Slice** (the default): a soft swish of air over a low thump, with no note of its own (`Slice*.wav`)
- **Filter**: a quiet slice while a filter sweeps across the song itself (`Core/CrossfadeSweep.h`), up for an upward cut and down for a downward one. Perfect cuts leave a short echo in time with the beat
- **Original**: a slice with a drum hit (`Drum*.wav`)

The music on the results screen (`Win`, `Record` and `Lose`) comes from ElevenLabs Music, as a pair of files for left and right.

## Textures

`python tools/make-textures.py` paints `unreal/Art/Surface.png`: metal panels in red, rock in green and engraved lines in blue. `python tools/make-worlds.py` paints the walls, rooms, shops, signs and street of Neon City and the ice and snow of Aurora, the coral, sand and sunlight of Deep Reef, and the marble and carvings of Sky Temple (on a Mac, because it draws the letters with AppKit). Run `unreal/Scripts/make_content.py` in the editor afterwards. The worlds are laid out in `CrossfadeWorlds.cpp`, apart from the mountains of Nightfall in `CrossfadeMeshes.cpp`.

The deer, trees, sea animals, kelp, stones, doves and scooters are shaped by a Blender script, which writes `unreal/Content/Models/Models.bin`: `blender -b --factory-startup -P unreal/Scripts/make_models.py -- preview.png`. The picture shows every model. Name some after it to show only those.

[The running list](docs/roadmap.md) shows what is built and what might come next.

## Test

```powershell
pwsh tools/test-rhythm.ps1
```

This checks the beat and block code on a PC, without Unreal or a headset. [How blocks follow the song](docs/rhythm-analysis.md) explains the patterns and how to compare songs.

For an offline tour of the four screens, run the Windows development build with `-CrossfadeDemo -CrossfadeShots -CrossfadeScreens`. It uses sample search results and the training track. [Preview instructions](docs/quest.md#preview-the-orbit-screens) explain where to find the captures.

The speech and voice models are used under the MIT License. See [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).
