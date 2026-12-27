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

Open **Jigga** from the app library under **Unknown Sources**. Add `-Content` after editing the shaders in `unreal/Scripts/make_content.py`, and `-Configuration Shipping` for a build without logging.

## Nightfall menu

The Nightfall menu opens with a 4 × 3 grid. **+ Add Music** opens search. **Can I Get A** is pinned beside it and previews automatically. Point at another cover and pull either trigger to hear that track. Use the arrows for more songs.

Select **Play** to stop the preview and prepare the level. The spinning ring follows decoding, rhythm analysis and playback preparation. The level starts automatically from the beginning.

Tap the left control to cycle through **Easy**, **Normal** and **Hard**. The right control cycles through **Left**, **Right** and **Both** for the sabers. Open **Settings** for volume and beat delay. Select **Done** or press B/Y to return to the difficulty controls. If the cubes arrive early, increase the delay.

| Control | Action |
|---|---|
| Trigger | Select |
| A or X | Select in menus, and pause or resume |
| Left Menu button | Pause and resume |
| B or Y | Pause a song, or return to songs from the pause or results screen |

**Quit** on the song list, pause and results screens closes the game.

## Add songs

The APK contains no music. The build script with `-Install` copies the original **Can I Get A** file from `og_sounds` if present. It leaves saved songs in place. The Quest grid shows that starter and songs saved through search.

Select **+ Add Music** and use the controller keyboard. Results update after a short pause. Choose a cover, verify the title, then choose **Save to Quest** for music you have permission to download. B/Y backs out or cancels a transfer. Saved tracks appear newest first after the starter. Artwork stays available offline once loaded.

To remove a saved song, select its cover, choose **Delete**, then confirm. The pinned song has no delete button. Uninstalling the app removes the library.

## Troubleshooting

- **Multiple devices**: Run `adb devices` and add `-Serial YOUR_SERIAL` to the build command. The status should be `device`. For `unauthorized`, put on the headset and accept the USB debugging prompt.
- **Install fails with a version or signature error**: The app on the headset came from a different build or signing key. Uninstalling it first also deletes its songs.

## Change the rhythm

The beat detection and block patterns are in `unreal/Source/Jigga/Core`. Check changes with `pwsh tools/test-rhythm.ps1`. [How blocks follow the song](rhythm-analysis.md) explains them.
