# app-android (M3) — GTTDroid companion app

Kotlin + Jetpack Compose app that drives the portable engines from
[`gtt-core`](../gtt-core) and [`gtt-radio-plugin/core`](../gtt-radio-plugin/core)
through a thin JNI bridge. Nothing in `gtt-core/` knows about Android: the app
supplies file descriptors, the engine only ever sees `gtt_stream` callbacks.

```
Compose UI (screens, view models)
      │
GttNative.kt (JNI surface, GttResult/GttNativeException)
      │
jni_bridge.cpp  ──  fd_stream.cpp (dup + read/write callbacks)
      │
gtt-core (zip_obb, osw, audio probe)   gtt-radio-plugin/core (scan, manifest, config)
```

## Screens

| Screen | What it does |
|---|---|
| Home | Finds the GTA: SA data/OBB/mods folders, shows free space, plugin state and the Shizuku status with install/setup/grant actions. |
| Radio Studio | Scans a folder (direct path or SAF copy), probes MP3/WAV headers, packs `.osw` + `.osw.idx`, exports both through SAF, keeps a `.bak` of the previous archive. |
| Custom Radio | Writes `gtt_radio.ini` for the AML plugin: station name, game-readable folder, icon, volume, shuffle, recursive scan, autostart and the three classic playback modes (`random`, `sequential`, `radio`). Installs the file directly or through Shizuku. |
| OBB Patcher | Lists STORE entries of an OBB, replaces one in place, extracts one, or compacts into a new file. Deflated/encrypted/ZIP64 entries are reported, never modified. |
| About | Versions, license, links. |

## Change detection (manifest auto-sync)

Radio Studio keeps a manifest of the last synced folder in
`filesDir/radio_manifest.txt` (same `name` + `size` + `mtime_ms` format the
plugin writes as `gtt_radio.manifest`).

* Opening the screen (or coming back to it) runs `GttNative.radioRescan(...)`,
  a directory walk plus a text diff — no audio probing, no packing.
* When something changed, a banner shows `+2 new, -1 removed, ~1 modified`
  with a one-tap **Scan & Update Radio** button.
* The button rescans, then repacks the `.osw` **only if the diff is non-empty**;
  an unchanged folder shows "Radio is up to date" and nothing is rewritten.
* A successful pack stores the new manifest, so the next diff starts from the
  synced state.

## Storage access

| Android | OBB / folder access | Notes |
|---|---|---|
| 7–10 | Direct paths with `READ/WRITE_EXTERNAL_STORAGE` | `requestLegacyExternalStorage` is set for Android 10. |
| 11+ | SAF for user files; Shizuku for `Android/data` | Shizuku is optional, never bundled, and only used to write into the game folder. |

Large files are never loaded into RAM: every engine call streams through a
64 KB buffer over a duplicated file descriptor, and operations can be cancelled
from the UI (`opCancel`).

## Build and test

```sh
cd app-android
# local.properties: sdk.dir=/path/to/Android/Sdk  (or set ANDROID_HOME)
./gradlew :app:testDebugUnitTest     # JVM unit tests (no device needed)
./gradlew :app:assembleDebug         # APK with both ABIs
```

Requirements: JDK 17+, Android SDK 35, NDK 27.2.12479018, CMake 3.22+. The JNI
build compiles the engine sources straight from the repository — there are no
copies to keep in sync.

## Localization

Every user-facing string lives in `res/values/strings.xml` (English) and
`res/values-ar/strings.xml` (Arabic); the two files must keep identical keys.

## License

GPL-3.0-or-later. The app ships no game assets and is not affiliated with
Rockstar Games.
