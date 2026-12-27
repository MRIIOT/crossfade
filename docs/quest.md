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

In the [Nightfall menu](menu/nightfall-native.png), point at a track and pull either trigger. The spinning ring follows decoding, rhythm analysis and preparation for playback. Short stages can finish between frames. When the song is ready, the bar shows its BPM, duration and **Play**. Use the arrows to browse five tracks per page.

Choose **Easy**, **Normal** or **Hard**, then **Left**, **Right** or **Both** for the sabers. Open **Settings** for volume and beat delay. Select **Done** or press B/Y to return to the difficulty controls. If the cubes arrive early, increase the delay.

| Control | Action |
|---|---|
| Trigger | Select |
| A or X | Select in menus, and pause or resume |
| Left Menu button | Pause and resume |
| B or Y | Pause a song, or return to songs from the pause or results screen |

**Quit** on the song list, pause and results screens closes the game.

## Add songs

The APK contains no music. Copy songs to the headset, then restart Jigga:

```powershell
adb push og_sounds/. /sdcard/Android/data/com.jigga.game/files/Music/
```

Uninstalling the app deletes those copies.

## Troubleshooting

- **Multiple devices**: Run `adb devices` and add `-Serial YOUR_SERIAL` to the build command. The status should be `device`. For `unauthorized`, put on the headset and accept the USB debugging prompt.
- **Install fails with a version or signature error**: The app on the headset came from a different build or signing key. Uninstalling it first also deletes its songs.

## Change the rhythm

The beat detection and block patterns are in `unreal/Source/Jigga/Core`. Check changes with `pwsh tools/test-rhythm.ps1`. [How blocks follow the song](rhythm-analysis.md) explains them.
