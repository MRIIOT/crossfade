# Run Jigga on Quest over USB

The game runs in Quest Browser. A Windows PC serves it over a USB data cable. No Quest Link session is needed. To play without a PC or browser, [install the native APK](#install-the-apk).

## First run

1. Install [Node.js](https://nodejs.org/) with npm (Node 22.12 or newer) and [Android SDK Platform-Tools](https://developer.android.com/tools/releases/platform-tools). Add the folder containing `adb.exe` to PATH if it is outside the Android SDK.
2. Follow [Meta's device setup](https://developers.meta.com/vr/documentation/native/android/mobile-device-setup/) to enable Developer Mode for your Quest and install the Windows ADB driver. Connect the headset and allow USB debugging for your PC in the headset.
3. Open PowerShell in the project folder. Run `npm.cmd install` once, then start the game with the command below.

```powershell
npm.cmd run quest
```

If the browser stays closed, open **http://localhost:5173/** in Quest Browser. Select the VR option on the page and grant the browser's permission request. Keep the cable connected and clear of your arms. Press **Ctrl+C** in PowerShell to stop the server.

## Troubleshooting

- **Multiple devices** — Run `adb devices` and use the headset serial in `npm.cmd run quest -- -Serial YOUR_SERIAL`. Its status should be `device`. For `unauthorized`, put on the headset and accept the USB debugging prompt.
- **Port in use** — Stop any other Vite server on port 5173 before starting the helper. It reuses an identical ADB tunnel and leaves other mappings alone.
- **Connection lost** — Reconnect USB and restart the helper. It uses [Meta's local server workflow](https://developers.meta.com/vr/documentation/web/browser-remote-debugging/) with `adb reverse tcp:5173 tcp:5173`. Use the headset's localhost address for WebXR. A plain HTTP LAN address may disable VR.

## Install the APK

In the [Nightfall menu](menu/nightfall-native.png), point at a track and pull either trigger. The spinning ring follows decoding, rhythm analysis and preparation for playback. Short stages can finish between frames. When the song is ready, the bar shows its BPM, duration and **Play**. Use the arrows to browse five tracks per page.

Choose **Easy**, **Normal** or **Hard**, then **Left**, **Right** or **Both** for the sabers. Open **Settings** for volume and beat delay. Select **Done** or press B/Y to return to the difficulty controls. If the cubes arrive early, increase the delay.

The APK is a native VR app made with Unreal Engine 5.9 (`unreal/`). It opens straight into VR and needs neither a PC nor a browser. With the headset connected, and Unreal's Android support, the Android SDK and NDK 27 installed, run:

```powershell
npm.cmd run apk -- -Install
```

Open **Jigga** from the app library under **Unknown Sources**. Add `-Content` after editing the shaders in `unreal/Scripts/make_content.py`, and `-Configuration Shipping` for a build without logging.

| Control | Action |
|---|---|
| Trigger | Select |
| A or X | Pause and resume |
| B or Y | Return to songs, from the pause or results screen |

The APK contains no music. Copy songs to the headset, then restart Jigga:

```powershell
adb push og_sounds/. /sdcard/Android/data/com.jigga.game/files/Music/
```

Uninstalling the app deletes those copies.

The beat detection and cube patterns in `unreal/Source/Jigga/Core` are a C++ port of `src/tempo.js` and `src/game.js`. Change both together.

`npm.cmd run apk:web` builds the earlier launcher in `android/`, which runs the web game in Quest Browser. It shares the native app's package name and has a lower version, so it can't be installed over it.
