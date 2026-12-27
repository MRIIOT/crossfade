# Build Jigga for Quest

## Set up the headset

1. Install [Android SDK Platform-Tools](https://developer.android.com/tools/releases/platform-tools). Add the folder containing `adb.exe` to PATH if it is outside the Android SDK.
2. Follow [Meta's device setup](https://developers.meta.com/vr/documentation/native/android/mobile-device-setup/) to enable Developer Mode for your Quest and install the Windows ADB driver.
3. Connect the headset over USB and allow USB debugging in the headset.

## Build and install

The game is an Unreal Engine 5.9 project in `unreal/`. It opens straight into VR, and needs no PC once installed. With the headset connected, and Unreal's Android support, the Android SDK and NDK 27 installed, run:

```powershell
pwsh tools/build-native.ps1 -Install
```

To include lyrics, the swear filter and karaoke, first run `pwsh tools/get-models.ps1`. It fetches and checks the pinned Whisper and Spleeter models and ONNX Runtime, then builds whisper.cpp with NDK 27, CMake and Visual Studio's C++ tools. The results are ignored by Git.

Open **Jigga** from the app library under **Unknown Sources**. Add `-Content` after editing the shaders in `unreal/Scripts/make_content.py`, and `-Configuration Shipping` for a build without logging.

## Orbit menu

[Library](menu/orbit/library.jpg) · [Settings](menu/orbit/settings.jpg) · [Saved song](menu/orbit/selected.jpg) · [Delete confirmation](menu/orbit/delete.jpg) · [Pause](menu/orbit/pause.jpg)

Orbit shows up to six songs at a time. **Add Music** at the top left opens search. **Can I Get A** is pinned first and previews automatically. Aim the white center of either laser ring at another record and pull the trigger to preview it. The orange ring follows your left hand and cyan follows your right. Long titles scroll automatically.

Move either thumbstick right or down for later songs and left or up for earlier ones. Hold the stick farther to scroll faster. For large libraries, point and press anywhere along the bar below the records or drag it with the trigger held. Starting a level moves that song just after **Can I Get A**. Previewing leaves the order alone.

Select **Play** to stop the preview and open the modifiers. The song loads meanwhile, and the spinning ring follows its progress. A song whose beat is already saved is ready almost at once. Point at a dial to see what it does and pull the trigger to switch it, then select **Play** again to start. If the song is still loading, it starts as soon as it is ready. **Back** or B/Y returns to your library.

The round arrow at the right turns between four pages. **Blocks** has arrows, scoring, doubles and speed. **Stage** has walls, bombs, energy, trails, the drop and memory. **Words** has bleeps. **Practice** slows the song down, starts it partway through or lets you tap the beat, and lasts until you choose another song. **Reset** puts all three back.

On pause, the ring around the record marks your position in the song. **Resume** continues there, **Restart** starts the level over, and **Songs** returns to your library.

Tap the dial left of **Play** to cycle through **Easy**, **Normal** and **Hard**. Easy is as busy as Hard was before blocks had arrows, and best scores start again with the new scoring. The right dial cycles through **Left**, **Right** and **Both** for the sabers. The gear at the top right opens **Settings**. Adjust volume and beat delay with the minus and plus buttons. Select **Done** or press B/Y to return. If the cubes arrive early, increase the delay.

| Control | Action |
|---|---|
| Trigger | Select |
| A or X | Select in menus, and pause or resume |
| Left Menu button | Pause and resume |
| B or Y | Open or close the tuning desk during a song, or return to songs from the pause or results screen |
| Hold the trigger and slide | Turn a knob on the tuning desk |

**Quit** on the song list, pause and results screens closes the game.

## Add songs

The APK contains no music. The build script with `-Install` copies the original **Can I Get A** file from `og_sounds` if present. It leaves saved songs in place. The Quest grid shows that starter and songs saved through search.

Select **Add Music** and use the controller keyboard. Results update after a short pause. Choose a cover, verify the title, then choose **Save to Quest** for music you have permission to download. B/Y backs out or cancels a transfer. New downloads appear after the pinned and last played records. Artwork stays available offline once loaded.

To remove a saved song, select its cover, choose **Delete**, then confirm. The pinned song has no delete button. Uninstalling the app removes the library.

To make the game learn a song from scratch, select its cover, choose **Relearn**, then confirm. Its best scores stay.

## Troubleshooting

- **Multiple devices**: Run `adb devices` and add `-Serial YOUR_SERIAL` to the build command. The status should be `device`. For `unauthorized`, put on the headset and accept the USB debugging prompt.
- **Install fails with a version or signature error**: The app on the headset came from a different build or signing key. Uninstalling it first also deletes its songs.

## Preview the Orbit screens

Run the Windows game with `-JiggaDemo -JiggaShots -JiggaScreens` to capture [Search](menu/orbit/search.jpg), [Save to Quest](menu/orbit/ready-to-download.jpg), [the gameplay HUD](menu/orbit/hud.jpg), and [Results](menu/orbit/results.jpg). The game writes `orbit1.png` through `orbit4.png` in `unreal/Saved` and exits. The tour uses sample search results, local artwork and the training track. It skips the network and forces a new best score for the final screenshot.

## Test on the headset

In a development build, a file named `demo.txt` in `/sdcard/Android/data/com.jigga.game/files` makes the game play itself. It can hold the same options as the command line, such as `-JiggaSong="Can" -JiggaLyrics=1`. Delete it afterwards.

## Change the rhythm

The beat detection and block patterns are in `unreal/Source/Jigga/Core`. Check changes with `pwsh tools/test-rhythm.ps1`. [How blocks follow the song](rhythm-analysis.md) explains them.

The Orbit PNGs ship in `unreal/Content/MenuArt/Orbit`. To regenerate them from the project root, run `blender -b --factory-startup --python-exit-code 1 -P unreal/Scripts/orbit.py` with Blender 5.3. To test on a PC, add `-JiggaDemo` with `-JiggaSong=` and the start of a file name in `unreal/Saved/Music`. `-JiggaLevel=0` to `2`, `-JiggaStart=0` to `3` and `-JiggaSlow=0` to `2` choose how it plays, `-JiggaFilm=1 -JiggaFilmName=test` takes a picture every second (default 25 frames, override with `-JiggaFilmFrames=300`), `-JiggaWordModel=0` to `2`, `-JiggaVoiceModel=0` to `1`, `-JiggaSwears=0` to `2`, `-JiggaLyrics=1` and `-JiggaKaraoke=1` choose the models, `-JiggaClumsy` hits walls and bombs, and `-JiggaIdle` misses everything. For desktop screenshots use `-JiggaDemo -JiggaShots -JiggaOrbit -JiggaTips` with a starter WAV and three test WAVs in `unreal/Saved/Music`. The last shot displays the deletion prompt and leaves the files intact.
