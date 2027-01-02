# AGENTS.md — the rules this repository does not bend

This file is for anyone — human or AI — making changes here. It is short on
purpose: each rule exists because breaking it already caused a bug.

## What GTTDroid is

A modding toolkit for the Android release of **GTA: San Andreas**. Three
pieces, one shared core:

```
gtt-core/         pure C11 / C++17. No Android, no JNI, no JVM.
gtt-radio-plugin/ AML (AndroidModLoader) C++ custom-radio mod.
app-android/      Kotlin + Jetpack Compose UI, thin JNI bridge over gtt-core.
```

## 1. `gtt-core` stays portable

* **No Android, JNI, JVM or Kotlin dependency may appear in `gtt-core/`**, not
  even behind `#ifdef`. The desktop UI (`GTTDesk`) links the same library, and
  the Android build is only one consumer of it.
* Public headers in `gtt-core/include/gtt/` are C-compatible: opaque handles,
  explicit `gtt_error` codes, no C++ types in the ABI, no `#include <jni.h>`.
* File access goes through the `gtt_stream` callbacks. Do not add `fopen` on a
  caller-supplied path in library code — Android reaches its files through SAF
  and Shizuku file descriptors, not paths.
* Third-party code is vendored unmodified and recorded in
  `gtt-core/third_party/NOTICE.md` and `THIRD_PARTY.md`. Adding a new
  dependency needs a license review first.

## 2. Low-RAM, low-storage is the design target

The reference device is an **Oppo A15**: 2–3 GB RAM, 32 GB eMMC, Android 10
(API 29), and roughly **1.4 GB free** while a 50–60 MB station is installed.

* **Stream, never slurp.** Fixed 64 KiB buffers, byte-range windows, no
  `readAllBytes`, no whole-archive-in-memory, no `ByteArray(size)` sized by a
  file length.
* **Nothing is stored twice.** A rebuilt station costs one copy of the selected
  tracks, not one copy per slot. Scratch folders are swept in `finally`
  (`data/Scratch.kt`), and the revert keeps a marker instead of a 60 MB copy.
* **Estimate before writing.** `gtt_osw_rebuild_estimate()` / `oswEstimate`
  exist so the UI can refuse an install that will not fit instead of failing
  halfway with `ENOSPC`.
* Peak RSS is asserted in tests (`test_convert` fails above 12 MB for a 120 s
  conversion). Keep that true.

## 3. Never invent memory offsets

`libGTASA.so` offsets, symbol addresses and struct layouts **must come from a
verified symbol table or a published reference** (see `gtt-radio-plugin/docs/`).
Guessing an offset ships a crash to other people's phones. If it is not
verified, the feature waits.

## 4. No silent false success

The install path is the one place where a lie is worse than an error:

* `gtt-core` refuses a rebuild that replaced no slot and an encoded stream that
  is empty (`gtt_osw_rebuild()`).
* The converter refuses output that decoded no frame, lost more than 2 % of the
  payload, or (CBR only) came out shorter than 75 % of the duration its own
  bitrate implies (`check_decode_health()`).
* `RadioInstaller.verifyInstalled()` reopens the placed `.osw` / `.osw.idx`,
  checks the size against what was written and that every replaced slot
  decodes. On failure it deletes the archive so the game falls back to the OBB.

If you touch any of this, keep the failure modes intact and extend the tests in
`gtt-core/tests/test_convert.c` and `gtt-core/tests/test_rebuild_dedup.c`.

## 5. License and attribution hygiene

* GPL-3.0-or-later, SPDX header on every source file.
* **No game assets, ever.** No `.osw`, `.obb`, `.img`, `.txd`, no audio ripped
  from the game, no Rockstar artwork. Tests build their own synthetic archives.
* Vendored code and fonts keep their notices (`THIRD_PARTY.md`,
  `gtt-core/third_party/NOTICE.md`). The wordmark is generated from **Chomsky**
  (SIL OFL 1.1) by `tools/gen_logo.py`; the font binary is never committed.

## 6. English and Arabic stay in lockstep

`app-android/app/src/test/.../StringParityTest.kt` fails when the two catalogs
diverge, when placeholders (`%1$s`, `%2$d`) differ, or when a technical string
loses its BiDi isolation. Concretely:

* every new `values/strings.xml` key needs a `values-ar/strings.xml` twin in the
  same commit;
* paths, file names, versions and sizes shown inside Arabic text are wrapped in
  `ltr()` (U+2066 … U+2069) or rendered with `LtrText`;
* Arabic labels never use `letterSpacing`, and their line boxes are tall enough
  for descenders.

## 7. UI conventions

* Material 3, dark charcoal (`#0E1116`) with the amber primary (`#FFB74D`).
* One radius scale from the theme (`extraSmall` 8 → `extraLarge` 28). Do not
  hard-code a corner radius.
* `16.dp` screen padding, `12.dp` between cards, and every card is a
  `SectionCard` unless it is the hero or an empty state.
* Anything that expands or appears (banners, diagnostics, the success receipt)
  animates with `AnimatedVisibility` / `animateContentSize`.
* Every empty state says what is missing, why, and offers the one button that
  fixes it (`EmptyState`).

## 8. Android 5.0 is the floor, Shizuku is above it

`minSdk = 21`, `targetSdk = 35`, both `armeabi-v7a` and `arm64-v8a`.

* **Nothing from `rikka.shizuku.*` may load below API 29.** The client AARs
  declare `minSdk` 23/24, so `AndroidManifest.xml` overrides their floor with
  `tools:overrideLibrary`; the override is only safe because
  `data/ShizukuBridge.kt` is the single file that imports them, and every entry
  point in `ShizukuSupport` returns early with an explicit
  `Build.VERSION.SDK_INT < Build.VERSION_CODES.Q` check. A new call site that
  skips that check is a `NoClassDefFoundError` on Android 5.0, not a lint nit.
* **No new API-24+ call without a guard.** Lint `NewApi` is an error here;
  `ContextCompat` / `ActivityCompat` first, an explicit version branch second,
  and the branch must do the same thing, not nothing.
* **The native side needs one shim.** 32-bit bionic before API 24 has no 64-bit
  `fseeko`/`ftello`; `app/src/main/cpp/stdio_off64_compat.c` supplies them and
  fails with `EOVERFLOW` past 2 GB rather than truncating. Do not compile
  `gtt-core` at `android-21` for 32-bit without it.
* **Legacy icons are bitmaps.** Adaptive icons only exist from 26;
  `mipmap-{mdpi..xxxhdpi}/ic_launcher[_round].png` are generated by
  `tools/gen_logo.py` and are what Android 5–7 launchers draw. `supportsRtl`
  stays `true` and every new screen must survive RTL.

## 9. Before you push

```sh
cmake -S gtt-core -B build -DCMAKE_BUILD_TYPE=Release -DGTT_WARNINGS_AS_ERRORS=ON
cmake --build build -j && ctest --test-dir build --output-on-failure
cd app-android && ./gradlew testDebugUnitTest lintDebug assembleDebug
```

`-Wall -Wextra` clean, all CTest suites green (Release, Debug and
ASan+UBSan), all JVM tests green, `lintDebug` with **zero `NewApi` errors**.
`git diff -- gtt-core/` should be empty for a UI-only change.

Releases are tags: see [`docs/RELEASING.md`](docs/RELEASING.md).
