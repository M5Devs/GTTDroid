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
| Radio Studio | Three steps: pick music, pick a station, install. It rebuilds the vanilla `<CODE>.osw` (from `files/audio/STREAMS` or `main.*.obb`) so only the large music slots change, keeps DJ/jingle entries byte-identical, strips ID3 tags, backs the original up in app storage and writes `.osw` + `.osw.idx` back into the game. The raw pack/export workflow lives under *Advanced details*. |
| Custom Radio | Needs the AML plugin, and says so with a *Use Radio Studio instead* button when AML is missing. Writes `gtt_radio.ini` for the AML plugin: station name, game-readable folder, icon, volume, recursive scan, autostart and the three playback modes (`random`, `sequential`, `radio`). The playback chips are the only switch for shuffling — they set `shuffle = (playback == "random")`, so the INI can never hold two contradicting values. Installs the file directly or through Shizuku. |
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

## Package identity

`applicationId` / `namespace` are `com.m5dev.gttdroid`; every Kotlin package, the
manifest and the JNI exports (`Java_com_m5dev_gttdroid_*`) follow it. Renaming the package
means renaming the native symbols too, otherwise every call fails with
`UnsatisfiedLinkError` — `nm -D lib/armeabi-v7a/libgttdroid.so` must list
`Java_com_m5dev_gttdroid_native_GttNative_version` and friends.

## Storage access

| Android | OBB / folder access | Notes |
|---|---|---|
| 7–10 | Direct paths with `READ/WRITE_EXTERNAL_STORAGE` | `requestLegacyExternalStorage` is set for Android 10. |
| 11+ | SAF for user files; Shizuku for `Android/data` | Shizuku is optional, never bundled, and only used to write into the game folder. |

Large files are never loaded into RAM: every engine call streams through a
64 KB buffer over a duplicated file descriptor, and operations can be cancelled
from the UI (`opCancel`).

Permissions: `READ_EXTERNAL_STORAGE` (maxSdk 32), `WRITE_EXTERNAL_STORAGE`
(maxSdk 29) and `requestLegacyExternalStorage` for Android 10 direct paths. The
app posts no notifications, so `POST_NOTIFICATIONS` is not requested.

### SAF failure handling (Android 10 / ColorOS)

Every picker launch goes through `launchSafe()`, which turns
`ActivityNotFoundException`, `SecurityException` and OEM-intent breakage into an
error message instead of a crash. `takePersistableUriPermission()` is called
defensively: providers that refuse a persistable grant only log a warning
because the copy happens in the current session anyway. Tree traversal in
`SafFiles.copyTree()` guards `DocumentFile` calls at every level (a provider can
throw on `listFiles()`/`name`/`isDirectory`), caps recursion depth and reports
how many files were skipped. When the picker returns something that is not a
document tree, the screen switches to a **direct path fallback**: a validator
(`PathCheck.inspect`) reports existence/readability/audio count and offers
quick-pick chips for `/sdcard/Music`, `/storage/emulated/0/Music` and
`/sdcard/Download`.

Unexpected failures are reported through `ErrorCenter` into one copyable
dialog; `GttApplication` installs a default uncaught-exception handler that
writes `filesDir/crash_last.txt` before the process dies, and the next launch
shows that report.

### Radio Studio: the three-tap install

1. **Pick your music** — SAF folder (copied to a cache working set) or a typed
   direct path. Tracks show a state, never a scary warning: `Ready`,
   `Auto-cleaned (ID3)`, or `Unreadable file`.
2. **Choose a station** — the eleven vanilla SA stations with localized names;
   Radio Los Santos is preselected and marked *Recommended*. The police radio
   (`AA`) is deliberately absent because overwriting it breaks the wanted
   level dispatch.
3. **Install** — free-space is checked first (`~X needed · Y free`, plus the
   size of the backup copy). Failures are actionable: *game has not unpacked
   its audio yet* or *Android blocked the write, grant access below*, each with
   a one-tap fix. Success shows a success card with *Open GTA: SA* and
   *Restore original radio*.

`RadioInstaller` resolves the original in this order: `files/audio/STREAMS`
(direct path, then the persisted SAF tree) and last the OBB through
`ParcelFileDescriptor`. Writes go to the direct directory when it is writable,
otherwise through the SAF tree the user granted once
(`Android/data/com.rockstargames.gtasa/files`). Originals are copied into
`filesDir/station_backup/<CODE>/` together with a `state.txt` marker, which is
what "Restore original radio" uses to put the file back — or to delete the
override when the station had no file before.

### RTL and BiDi

Paths, package ids, file names and sizes are rendered through `LtrText` /
`ltr()` (Unicode LRI/PDI isolates), so an Arabic paragraph can no longer turn
`/storage/emulated/0/...` into `storage/emulated/0//...`, flip `1.4 GB` into
`GB 1.4`, or collapse `.osw.idx` into `..osw.idx`. Buttons use
`heightIn(min = 48.dp)` with two-line labels instead of a fixed height, which is
what clipped `اختر مجلدًا (SAF)` and `تثبيت عبر Shizuku` on narrow screens.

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
`res/values-ar/strings.xml` (Arabic); the two files must keep identical keys,
and `StringParityTest` enforces it (keys, plurals and `%1$s` placeholders) on
every JVM test run. Counts use `<plurals>` — Arabic has six quantity forms, so
`"1 tracks"` cannot reappear.
Arabic strings embed `\u2066`/`\u2069` around Latin technical fragments so the
rendered order matches the source order.

## License

GPL-3.0-or-later. The app ships no game assets and is not affiliated with
Rockstar Games.
