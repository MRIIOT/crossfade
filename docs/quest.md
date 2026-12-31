# Build CROSSFADE for Quest

## Set up the headset

1. Install [Android SDK Platform-Tools](https://developer.android.com/tools/releases/platform-tools). Add the folder containing `adb.exe` to PATH if it is outside the Android SDK.
2. Follow [Meta's device setup](https://developers.meta.com/vr/documentation/native/android/mobile-device-setup/) to enable Developer Mode for your Quest and install the Windows ADB driver.
3. Connect the headset over USB and allow USB debugging in the headset.

## Build and install

Open `unreal/Crossfade.uproject` to work in Unreal Engine 5.9. For a Quest build, install Unreal's Android support, the Android SDK and NDK 27. The game opens straight into VR and needs no PC once installed.

To include lyrics, the swear filter and karaoke, first run `pwsh tools/get-models.ps1`. It fetches and checks the Whisper and Spleeter models and ONNX Runtime, then builds whisper.cpp with NDK 27, CMake and Visual Studio's C++ tools. The results are ignored by Git.

Connect your headset, then run the following command from the repository root.

```powershell
pwsh tools/build-native.ps1 -Install
```

Omit `-Install` to build without a headset. The script prints the path to the APK under `unreal/Build/Quest`. Add `-Content` after editing the shaders in `unreal/Scripts/make_content.py`, and `-Configuration Shipping` for a build without logging.

Open **CROSSFADE** from the app library under **Unknown Sources**.

## Bring your library across

The new package, `com.crossfade.game`, installs alongside the previous app. Each installation has its own library, settings and scores. Leave the previous app installed and close both apps before copying saved downloads.

On Quest, the library recognizes tracks in its saved download list and files whose names end in a bracketed source ID before the extension. A fresh installation has its own empty download list. To transfer songs, keep their original filenames, including the bracketed IDs.

1. Run `adb shell pm list packages -3` and find the previous app's package name. Substitute that name for `OLD_PACKAGE` below, omitting the `package:` prefix.
2. Back up the previous music folder to a new folder on your PC. Check that the files arrived before copying them into the new app.

   ```powershell
   adb pull /sdcard/Android/data/OLD_PACKAGE/files/Music ./CrossfadeMusicBackup
   ```

3. Copy just the downloads with source IDs to the new installation. If you've already saved songs in CROSSFADE, check for matching filenames first because pushing replaces those files.

   ```powershell
   adb shell mkdir -p /sdcard/Android/data/com.crossfade.game/files/Music
   Get-ChildItem -LiteralPath ./CrossfadeMusicBackup -File |
       Where-Object { $_.BaseName -match ' \[[^\[\]]+\]$' } |
       ForEach-Object { adb push $_.FullName /sdcard/Android/data/com.crossfade.game/files/Music/ }
   ```

4. Open CROSSFADE and check your library. This copies audio only. Scores, settings and cached artwork remain in the earlier app.

## Orbit menu

[Empty library](menu/orbit/empty.jpg) · [Library](menu/orbit/library.jpg) · [Settings](menu/orbit/settings.jpg) · [Saved song](menu/orbit/selected.jpg) · [Delete confirmation](menu/orbit/delete.jpg) · [Pause](menu/orbit/pause.jpg)

When your library is empty, choose **Add Music** to open search. Orbit shows up to six saved songs at a time. Aim the white center of either laser ring at a record and pull the trigger to preview it. The orange ring follows your left hand and cyan follows your right. Long titles scroll automatically.

The [CROSSFADE logo](branding/README.md) shows a live equalizer around its record. Each bar follows a frequency range in the current preview. Switch records to see the ring respond to the new track.

Move either thumbstick right or down for later songs and left or up for earlier ones. Hold the stick farther to scroll faster. For large libraries, point and press anywhere along the bar below the records or drag it with the trigger held. In **Recent** order, starting a level moves that song to the front. Previewing leaves the order alone.

Select **Play** to stop the preview and open the modifiers. The song loads meanwhile, and the spinning ring follows its progress. A song whose beat is already saved is ready almost at once. Point at a dial to see what it does and pull the trigger to switch it, then select **Play** again to start. If the song is still loading, it starts as soon as it is ready. **Back** or B/Y returns to your library.

The round arrow at the right turns between four pages. **Blocks** has arrows, scoring, doubles and speed. **Stage** has walls, bombs, energy, trails and the drop. **Words** has bleeps. **Practice** slows the song down, starts it partway through or lets you tap the beat, and lasts until you choose another song. **Reset** puts all three back.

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

The APK contains no music. The build script installs the app without copying any songs. The Quest library shows saved downloads.

To send your own files, open the address on the main screen in a browser on the same Wi-Fi, then drop them on the page. The game must be open. It keeps the headset awake for five minutes after you take it off in the menu, and for as long as songs are arriving. The page is in `unreal/Content/Web` and its server in `CrossfadeDrop.cpp`. A file can be up to 1 GB, and 500 MB of the headset stays free.

Select **Add Music** and use the controller keyboard. Results update after a short pause. Choose a cover, verify the title, then choose **Save to Quest** for music you have permission to download. B/Y backs out or cancels a transfer. In **Recent** order, new downloads appear at the front. Artwork stays available offline once loaded.

To remove any saved song, select its cover, choose **Delete**, then confirm. Uninstalling the app removes the library.

To make the game learn a song from scratch, select its cover, choose **Relearn**, then confirm. Its best scores stay.

## Troubleshooting

- **Multiple devices**: Run `adb devices` and add `-Serial YOUR_SERIAL` to the build command. The status should be `device`. For `unauthorized`, put on the headset and accept the USB debugging prompt.
- **The song page doesn't open**: Check that the PC and headset are on the same Wi-Fi and that CROSSFADE is open. Type the address with `http://`. Guest networks often keep devices apart. The address can change when the headset reconnects.
- **Install fails with a version or signature error**: The app on the headset came from a different build or signing key. Uninstalling it first also deletes its songs.

## Preview the Orbit screens

Run the Windows game with `-CrossfadeDemo -CrossfadeShots -CrossfadeScreens` to capture [Search](menu/orbit/search.jpg), [Save to Quest](menu/orbit/ready-to-download.jpg), [the gameplay HUD](menu/orbit/hud.jpg), and [Results](menu/orbit/results.jpg). The game writes `orbit1.png` through `orbit4.png` in `unreal/Saved` and exits. The tour uses sample search results, local artwork and the training track. It skips the network and forces a new best score for the final screenshot.

## Test on the headset

In a development build, a file named `demo.txt` in `/sdcard/Android/data/com.crossfade.game/files` makes the game play itself. It can hold the same options as the command line, such as `-CrossfadeSong="Demo" -CrossfadeLyrics=1`. Replace `Demo` with the beginning of a saved song's filename. Delete `demo.txt` afterwards.

## Change the rhythm

The beat detection and block patterns are in `unreal/Source/Crossfade/Core`. Check changes with `pwsh tools/test-rhythm.ps1`. [How blocks follow the song](rhythm-analysis.md) explains them.

To check the animated logo on Windows, place a 16-bit stereo WAV named `Demo.wav` in `unreal/Saved/Music` and launch the desktop game with `-CrossfadeDemo -CrossfadeSong=Demo -CrossfadeOrbit -CrossfadeFilm=0.033333333 -CrossfadeFilmName=ring -CrossfadeFilmFrames=150 -UseFixedTimeStep -fps=30`. The frame sequence in `unreal/Saved` starts two seconds into the preview. The desktop test uses a silent clock. The headset reads the playing track's position from Android.

The Orbit PNGs ship in `unreal/Content/MenuArt/Orbit`. To regenerate them from the project root, run `blender -b --factory-startup --python-exit-code 1 -P unreal/Scripts/orbit.py` with Blender 5.3. To test on a PC, add `-CrossfadeDemo` with `-CrossfadeSong=` and the start of a file name in `unreal/Saved/Music`. `-CrossfadeLevel=0` to `2`, `-CrossfadeStart=0` to `3` and `-CrossfadeSlow=0` to `2` choose how it plays, `-CrossfadeFilm=1 -CrossfadeFilmName=test` takes a picture every second (default 25 frames, override with `-CrossfadeFilmFrames=300`), `-CrossfadeWordModel=0` to `2`, `-CrossfadeVoiceModel=0` to `1`, `-CrossfadeSwears=0` to `2`, `-CrossfadeLyrics=1` and `-CrossfadeKaraoke=1` choose the models, `-CrossfadeClumsy` hits walls and bombs, and `-CrossfadeIdle` misses everything. For desktop screenshots use `-CrossfadeDemo -CrossfadeShots -CrossfadeOrbit -CrossfadeTips` with four test WAVs in `unreal/Saved/Music`. The last shot displays the deletion prompt and leaves the files intact.
