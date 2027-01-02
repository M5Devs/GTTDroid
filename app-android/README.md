# app-android (M3) — GTTDroid companion app

**Runs on Android 5.0+ (`minSdk = 21`)**, `armeabi-v7a` and `arm64-v8a`,
`targetSdk = 35`.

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
| Radio Studio | Three steps: pick music, pick a station, install. It rebuilds the vanilla `<CODE>.osw` (from `files/audio/STREAMS` or `main.*.obb`) so only the large music slots change, keeps DJ/jingle entries byte-identical, strips ID3 tags, keeps a byte-free revert marker for the original and writes `.osw` + `.osw.idx` back into the game. The raw pack/export workflow lives under *Advanced details*. |
| Custom Radio | Needs the AML plugin, and says so with a *Use Radio Studio instead* button when AML is missing. Writes `gtt_radio.ini` for the AML plugin: station name, game-readable folder, icon, volume, recursive scan, autostart and the three playback modes (`random`, `sequential`, `radio`). The playback chips are the only switch for shuffling — they set `shuffle = (playback == "random")`, so the INI can never hold two contradicting values. Installs the file directly or through Shizuku. |
| OBB Patcher | Lists STORE entries of an OBB, replaces one in place, extracts one, or compacts into a new file. Deflated/encrypted/ZIP64 entries are reported, never modified. |
| About | Versions, license, links. |

## Nothing is kept twice

The phone this is built for has 32 GB of storage and about 1.4 GB free, and a
rebuilt station is 50-60 MB, so the app never holds a second copy of anything:

* **Scratch is deleted when the job ends**, not when the app exits. Apply, Pack
  and Convert run inside `try/finally`, and the `finally` calls
  `Scratch.sweep()` on `Dispatchers.IO` with `NonCancellable` — so a failed,
  cancelled or crashed run still leaves the cache empty. `GttApplication`
  sweeps again on every start, which is what catches a process that was killed
  mid-write (`cache/apply-*`, `cache/studio/*`, `cache/selection/*`,
  `cache/imports/*`, `cache/restore-*`, `files/station_stage`, stray `*.osw.tmp`).
  Only names GTTDroid owns are touched; the rest of `cacheDir` is left alone.
* **The revert keeps a marker, not a copy.** The original station ships inside
  the game's OBB, so `station_backup/<CODE>/state.txt` says `obb` and the 60 MB
  copy is deleted. "Restore original radio" re-extracts that entry from the OBB
  into cache scratch and puts it back. `backup` is used only when no OBB could
  be read at install time, and `created` when the station did not exist before
  (revert deletes ours). `Revert.marker()` is unit-tested for all four cases.
* **The pack output has no `.bak`.** `GTTDroid/out/<CODE>.osw` is scratch and
  can be rebuilt from the picks; a failed pack deletes its own partial file.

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

## Branding and launcher icon

The `GTT` wordmark, the adaptive icon and the About-screen mark are all generated
by [`tools/gen_logo.py`](../tools/gen_logo.py) from Chomsky (SIL OFL 1.1, see
[`THIRD_PARTY.md`](../THIRD_PARTY.md)); no font binary is shipped or needed — the
app only carries the resulting path data.

The launcher art is fitted to the 66 dp safe circle (max ink radius exactly
33 dp of the 108 dp canvas) so the letters stay whole under both the circular
and the squircle mask, and the foreground carries a 1.2% same-colour stroke:
Chomsky's hairlines are the first thing to disappear at 48 dp, and fattening
them in amber keeps the wordmark readable without tracing a muddy dark rim
through every counter. The themed-icon layer gets the same stroke in white.

| Resource | Role |
|---|---|
| `drawable/ic_launcher_background.xml` | solid `#0E1116`, the app's own `darkColorScheme.background` |
| `drawable/ic_launcher_foreground.xml` | flat `#FFB74D` (`primary`) wordmark, inside the 66 dp safe circle |
| `drawable/ic_launcher_monochrome.xml` | one-colour layer for Android 13+ themed icons |
| `mipmap-anydpi-v26/ic_launcher[_round].xml` | `<adaptive-icon>` wiring the three layers |
| `mipmap-{mdpi..xxxhdpi}/ic_launcher[_round].png` | API 21-25 fallback: real bitmaps (48–192 px), because several Android 5–7 launchers refuse a vector tile |
| `drawable/ic_gtt_mark.xml` | wordmark mark beside the About title, drawn at 22 dp tall with its own aspect |

Regenerate everything (all files are checked in, this is only needed after a
geometry or typeface change):

```
uv venv /tmp/logoenv && uv pip install --python /tmp/logoenv/bin/python fonttools pillow
/tmp/logoenv/bin/python tools/gen_logo.py --previews     # current face
/tmp/logoenv/bin/python tools/gen_logo.py --compare      # 4-way sheet
/tmp/logoenv/bin/python tools/gen_logo.py --face chomsky # or any pinned face
```

Four SIL OFL blackletter faces are pinned (`unifrakturcook` is the current one;
`chomsky`, `unifrakturmaguntia`, `grenzegotisch` are one flag away).
`docs/assets/gtt_logo_candidates.png` compares them — amber and white on
charcoal, plus 48 dp icons under a circle and a squircle mask.

The script fails the build of the artwork, not the app, if the letters get
closer than the optical gap, if the ink leaves the 66 dp circle, or if a path
uses a command outside the `MLHVQCZ` subset. `docs/assets/ic-launcher-{512,48}-
{circle,squircle}.png` are the resulting renders under both mask shapes.

## Package identity

`applicationId` / `namespace` are `com.m5dev.gttdroid`; every Kotlin package, the
manifest and the JNI exports (`Java_com_m5dev_gttdroid_*`) follow it. Renaming the package
means renaming the native symbols too, otherwise every call fails with
`UnsatisfiedLinkError` — `nm -D lib/armeabi-v7a/libgttdroid.so` must list
`Java_com_m5dev_gttdroid_native_GttNative_version` and friends.

## Where the vanilla station comes from

`RadioInstaller.openSource()` asks three places, in this order, and streams the
archive through a byte-range window — nothing is extracted unless the APK
stores that one asset as DEFLATE:

1. `Android/obb/<game>/main.*.obb` (and `patch.*.obb`), located case- and
   layout-insensitively inside the ZIP.
2. **The installed game APK** — `PackageManager.getApplicationInfo(...).sourceDir`
   plus every `splitSourceDirs` entry. GTA: SA **2.11.277 "AIO"** (2.46 GB) has
   no `main.*.obb` at all: its `assets/audio/streams/<CODE>.osw` lives inside
   `base.apk`, and an APK is a ZIP, so the same window reads it. Handing the
   2.46 GB file around is never necessary and never happens.

   This lookup only works because `AndroidManifest.xml` names the game in
   `<queries>`: since Android 11 the package manager throws
   `NameNotFoundException` for an installed app the calling manifest does not
   list, which read as "not installed" on a phone running 2.11.277 (and
   silently broke *Open game*, which needs the same visibility).
   `ManifestQueriesTest` compares `GamePaths.PACKAGE` with the `<queries>`
   block, and CI re-checks the built APK with `aapt2 dump xmltree`.
3. `files/audio/STREAMS/<CODE>.osw` (direct, Shizuku or the SAF tree), which may
   already be our own earlier output — hence last.

The APK scan tries `base.apk` first, then each split, and takes the first entry
it can read:

* **STORE** — read in place through a byte-range window (the OBB path), zero
  copies.
* **DEFLATE** — `aapt2` compresses every asset whose extension is not in its
  no-compress list, and `.osw` is not in it, so a store-built APK has the
  station at method 8. That one entry is inflated once into
  `cache/station-<CODE>.osw` by gtt-core's in-tree inflater (64 KiB windows,
  32 KiB history; flat RSS) and then read like a local file. The scratch is
  deleted when the install finishes and swept at the next start.
* any other method — named as such (`method=12`) instead of "not found".

When nothing is found anywhere, the error's **Technical details** list every
path tried, whether it was readable, how many entries each archive had, the
`.osw` names it really contains, and the last native refusal
(`GTT_ERR_…: …`), so an unpacked install, a packaged AIO build and an archive
gtt-core refused look different.

A `GameStatus` with a >500 MB APK and no OBB is flagged as AIO: Home shows
`AIO APK (2.46 GB) — no OBB needed` and the OBB row reads `not needed (AIO APK)`
instead of "missing". `Revert` gains an `apk` marker, so *Restore original*
re-extracts the vanilla station from the APK exactly as it does from the OBB,
without keeping a 60 MB copy on the phone.

## Storage access

| Android | How a station reaches `Android/data/<game>/files/audio/STREAMS` | Notes |
|---|---|---|
| 7–9 | Direct path after the runtime grant | Legacy storage is the default below API 29. |
| 10 (API 29) | Direct path after `WRITE_EXTERNAL_STORAGE` + `isExternalStorageLegacy()` | `requestLegacyExternalStorage="true"` is what keeps the flag true with `targetSdk = 35`; without the runtime grant the write is refused. |
| 10 + OEM block (ColorOS) | Shizuku (if installed) or a SAF tree over `files/` | Some ROMs return `EACCES` on `Android/data` even with the grant. |
| 11+ | Shizuku, or a SAF tree over `files/` | `Android/data` is hidden from app paths; Shizuku is optional and never bundled. |

`StorageAccess.report()` reads the whole picture in one pass — `SDK_INT`,
`isExternalStorageLegacy()`, the read/write grants, `mkdirs()` of the target,
a one-byte `<CODE>.probe` write (deleted immediately, errno kept:
`EACCES`/`EROFS`/`ENOSPC`/`EPERM`), a `ShizukuProbe` (`installed`, `ping`,
`permission`, `shell`, `uid`) and the persisted SAF tree. From that it picks `DIRECT`, `SHIZUKU` or
`SAF` and the exact action the **Grant storage access** button must run
(runtime permission → app settings when permanently denied → Shizuku
install/start/grant → SAF picker). The same card is on the Home dashboard and
above the Radio Studio install step, so both always agree, and it refreshes on
`ON_RESUME` so returning from Settings is enough.

The card's headline is derived once (`StorageReport.headline`) so it cannot
contradict the button: `READY_DIRECT` (green, a plain `File` write passed),
`READY_SHIZUKU` (green, "Ready via Shizuku" — the binder is granted *and* a
shell really answers), `NEED_PERMISSION` (amber, runtime grant missing) or
`BLOCKED` (amber, nothing can write). On Android 11+ a direct write is always
`false`, which used to read as "blocked" on a phone where Shizuku had already
been granted; that copy is only shown when no path exists at all.

Probing is cheap on purpose, because it used to run after every resume, binder
event and permission result: the shell answer (`sh -c true` through Shizuku) is
cached and dropped only by an explicit **Refresh**, a binder event or a
permission change, and `RefreshDebouncer` collapses a burst of requests into one
probe on `Dispatchers.IO`. Nothing in `StorageAccess`, `ShizukuSupport` or
`GameApk` touches the main thread; a debug build logs a stack trace the moment
it does.

Every write failure carries those lines as **Technical details** under the
banner (copyable), and the install itself streams once into
`<CODE>.osw.tmp` next to the destination — nothing is written unless the probe
passed, so a blocked ROM cannot leave a half-written station behind.

Permissions: `READ_EXTERNAL_STORAGE` (maxSdk 32), `WRITE_EXTERNAL_STORAGE`
(maxSdk 29), `requestLegacyExternalStorage` for Android 10 direct paths, and
`moe.shizuku.manager.permission.API_V23` (merged from the Shizuku client) plus
a `<queries>` entry so the optional Shizuku app stays visible on Android 11+.
The app posts no notifications, so `POST_NOTIFICATIONS` is not requested.

### Shizuku: the provider is mandatory

Shizuku does not push its binder to clients; the client asks for it through a
`ContentProvider` callback, so the app must declare
`rikka.shizuku.ShizukuProvider`:

```xml
<provider
    android:name="rikka.shizuku.ShizukuProvider"
    android:authorities="${applicationId}.shizuku"
    android:enabled="true"
    android:exported="true"
    android:multiprocess="false"
    android:permission="android.permission.INTERACT_ACROSS_USERS_FULL" />
```

Without it the app compiles and runs, but `Shizuku.pingBinder()` is `false`
forever and the card shows `NOT_RUNNING` on a device where Shizuku is running
and granted (the Oppo A73 / Android 12 report). `dev.rikka.shizuku:provider`
only adds the `moe.shizuku.client.V3_SUPPORT` meta-data; the component is the
app's job.

On top of the provider, `ShizukuSupport.startWatching()` registers
`addBinderReceivedListenerSticky` (fires at once when the binder is already
there), `addBinderDeadListener` and `addRequestPermissionResultListener`, and
`stopWatching()` removes the same instances. The Home dashboard refreshes on
every event, and its **Refresh** button drops the cached shell answer so
`pingBinder()` and `sh -c true` really run again. Each event is logged as
`GTTDroid/Shizuku: event=BINDER_RECEIVED ping=true`, so `adb logcat -s
GTTDroid/Shizuku` shows the sequence when a device still misbehaves.

### Shizuku is uid 2000: stream into the shell, never `cp` out of staging

Shizuku runs commands as `adb shell` (`uid 2000`), which **cannot open the
app's private folder** (`/data/user/0/<app>/…`, mode 0700, SELinux
`app_data_file`). A `cp /data/user/0/<app>/files/station_stage/MH/MH.osw
/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/audio/STREAMS/MH.osw`
therefore fails with `Permission denied` however good the grant is — the exact
`copy=cp failed` line from the Oppo A73 report.

`ShizukuSupport` never passes a private path to the shell as an input any more:

| Direction | Command | Who opens the file |
|---|---|---|
| app → game | `mkdir -p '<dir>' && cat > '<dst>.tmp' && mv -f '<dst>.tmp' '<dst>'` | the app streams 64 KiB windows into the process's stdin |
| game → app (backup) | `cat '<src>'` | the app reads stdout into its own file |
| verify | `wc -c < '<dst>'` | the shell, so a landed file is proven whole without reading it back |

`ShizukuShell` builds that text (POSIX single-quote escaping, unit-tested
against a real `/bin/sh`), `ShellStream.pump()` moves the bytes, and
`ShizukuSupport.ShellResult` carries the exit code plus the shell's `stderr`
into Technical details — `write MH.osw: exit=1: Permission denied` instead of
`cp failed`. A failed transfer removes `<dst>.tmp` (the rename never happens),
and a failed size check writes the backed-up original back.

Both the `.osw` and the `.osw.idx` go through the same path, and so does
`gtt_radio.ini` and a Custom Radio folder. The staged pair is verified locally
by `verifyInstalled()` *before* it is sent, which is the last moment its
content can be checked.

The station folder is chosen from what the shell sees: if `files/audio/streams`
(lower-case, as an AIO 2.11.277 package stores it) already exists it wins,
otherwise `STREAMS` is created.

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
