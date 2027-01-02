<p align="center">
  <a href="https://github.com/M5Devs/GTTDroid">
    <img src="docs/assets/gtt_logo.svg" alt="GTTDroid" width="300">
  </a>
</p>

<h1 align="center">Grand Theft Toolkit for Android</h1>
<p align="center"><em>A modding toolkit for the Android releases of GTA: San Andreas</em></p>

<p align="center">
  <a href="https://github.com/M5Devs/GTTDroid/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/M5Devs/GTTDroid/actions/workflows/ci.yml/badge.svg"></a>
  <a href="LICENSE"><img alt="License: GPL-3.0-or-later" src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue"></a>
  <img alt="Platform" src="https://img.shields.io/badge/platform-Android%205.0%2B-3DDC84">
  <img alt="No assets" src="https://img.shields.io/badge/game%20assets-none-lightgrey">
</p>

<p align="center">
  <a href="README.ar.md">اقرأ الدليل بالعربية</a> ·
  <a href="https://github.com/M5Devs/GTTDroid/releases">Releases</a> ·
  <a href="CONTRIBUTING.md">Contributing</a>
</p>

> **العربية** — GTTDroid صندوق أدوات حر لتعديل إصدارات أندرويد من لعبة GTA: San Andreas.
> الدليل الكامل بالعربية في [`README.ar.md`](README.ar.md).
> يضيف موسيقاك إلى محطة راديو داخل اللعبة بثلاث نقرات، بدون روت وبدون إضافات،
> ويحتوي المستودع على الشيفرة فقط: لا أصول من اللعبة ولا ملفات محمية.

GTTDroid is a modding toolkit for the Android releases of *Grand Theft Auto: San Andreas*
(and, later, other titles). It is split into small, independently useful pieces so the
heavy lifting can be shared by an Android UI, a desktop UI and command-line users.

| Component | Milestone | Status | Description |
|---|---|---|---|
| [`gtt-core`](gtt-core/) | M1 | **this repository** | Portable C11/C++17 library: surgical STORE-ZIP/OBB patcher and `.osw` audio archive packer/unpacker. No Android/JNI dependencies. |
| [`gtt-radio-plugin`](gtt-radio-plugin/) | M2 | implemented | Custom radio station plugin (AML / C++). |
| [`app-android`](app-android/) | M3 | implemented | Kotlin + Jetpack Compose UI with a thin JNI bridge over `gtt-core`. |

## Design constraints

`gtt-core` targets low-end Android devices (2–3 GB RAM, 32 GB eMMC):

* **Streaming only.** Files are never loaded whole; all I/O goes through a
  seekable-stream abstraction and uses fixed 64 KiB buffers.
* **No third-party dependencies.** CRC-32, ZIP parsing and audio probing are
  implemented here; the only system requirements are the C standard library and
  POSIX/Win32 file primitives.
* **No paths, no problem.** Callers supply `gtt_stream` implementations. The
  Android app plugs in `SAF`/`Shizuku` file descriptors; the bundled host
  implementation uses `FILE*` and is used by the CLI and tests.
* **C ABI.** Public headers are C-compatible (opaque handles + explicit error
  codes) so they can be consumed from JNI, C or C++.

## Building `gtt-core`

Requirements: CMake ≥ 3.16, a C11 and a C++17 compiler.

```sh
cmake -S gtt-core -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

This produces:

* `build/libgtt_core.a` — the static library,
* `build/gtt-cli` — a small command-line front end for local testing,
* `build/tests/*` — unit tests, registered with CTest.

Every target is built with `-Wall -Wextra` (add `-DGTT_WARNINGS_AS_ERRORS=ON` for
`-Werror`).
One portability note: 32-bit bionic before API 24 has no 64-bit `fseeko`/`ftello`,
so a standalone 32-bit cross-build of `gtt-core` needs `android-24` or newer (the
Android app supports `android-21` by supplying those two functions itself, see
`app-android/app/src/main/cpp/stdio_off64_compat.c`).
The library is plain C11 with no platform-specific headers in its public API, so
it cross-compiles with the Android NDK toolchain as-is:

```sh
cmake -S gtt-core -B build-android \
      -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
      -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 \
      -DGTT_BUILD_TESTS=OFF -DGTT_BUILD_CLI=OFF
```

## Using `gtt-cli`

```sh
# ZIP / OBB
gtt-cli zip list    assets.obb
gtt-cli zip extract assets.obb models/gta3.img models/gta3.img
gtt-cli zip replace assets.obb models/gta3.img new_gta3.img
gtt-cli zip compact assets.obb assets.compact.obb

# .osw audio archives
gtt-cli osw info   GENRL.osw GENRL.osw.idx
gtt-cli osw list   GENRL.osw GENRL.osw.idx
gtt-cli osw list   VANILLA.osw                  # no .idx: vanilla OBB copy
gtt-cli osw pack   ./GENRL GENRL.osw            # --all keeps non sound_/track_ files
gtt-cli osw profile GENRL.osw -                  # what the station's slots play at
gtt-cli osw apply  GENRL.osw - ./my-music out.osw   # slot-preserving rebuild
gtt-cli osw apply  GENRL.osw - ./my-music out.osw --rate 32000 --channels 1
gtt-cli osw estimate GENRL.osw - ./my-music      # output size, nothing is written
gtt-cli osw convert in.mp3 out.mp3 --rate 32000 --channels 1   # one file
gtt-cli osw unpack GENRL.osw GENRL.osw.idx ./GENRL-out   # --force overwrites

# misc
gtt-cli crc32 assets.obb
```

## Custom radio in three taps (Android app)

The app writes your music into an existing GTA: SA station: the vanilla
`<CODE>.osw` is read from `files/audio/STREAMS` (or straight out of
`main.*.obb`), rebuilt so only its large music slots change, and written back
with a matching `.osw.idx`. DJ speech, jingles and station idents are kept byte
for byte, ID3v2/ID3v1 tags are stripped while packing, and the original file is
backed up inside the app's private folder so "Restore original radio" always
works.

Storage is the part that used to hurt on a 1.4 GB-free phone with one 53 MB
compilation:

* **one copy, not one per slot.** Every music slot that reuses a track points at
  the same bytes in the archive (gtt-core dedupes by track), so a 53 MB
  compilation costs ~53 MB instead of slots x 53 MB;
* **no staging copies.** The station is read through a byte-range window, from
  `audio/STREAMS`, from the granted SAF tree, or straight out of `main.*.obb`,
  and the result is streamed once into `<CODE>.osw.tmp` next to the
  destination before being renamed into place. Nothing is extracted to the app
  cache;
* **the size is known before writing.** `oswEstimate` returns the `.osw`
  and `.idx` sizes from the track headers (exact unless tracks are converted),
  so the screen shows
  "~68 MB needed - 1.4 GB free" and Apply is disabled instead of failing
  halfway; an `ENOSPC` from the kernel is reported as `GTT_ERR_NO_SPACE` with
  the same numbers and never asks the user to delete personal files;
* **resilient OBB lookup.** Stations are found case-insensitively with `\` and
  `/` treated alike, trying `audio/streams/<CODE>.osw`, then
  `streams/<CODE>.osw`, then a root-level `<CODE>.osw`; when nothing matches,
  the app logs the `.osw` paths the OBB actually contains.

1. Pick a folder of MP3/WAV files and untick what you do not want: only the
   selected tracks reach the station.
2. Pick the station (Radio Los Santos is preselected).
3. Tap *Apply* and then *Open GTA: SA*.

### Why tracks used to play slow

A GTA: SA mobile slot plays MPEG audio at whatever sample rate and channel
count its frames carry: 32 kHz mono and 44.1 kHz stereo therefore play at
different speeds and pitches. Since `0.4`, gtt-core reads the format out of the
station's own music slots (`gtt_osw_detect_profile`) and converts every track
that does not match it: decode (minimp3), resample, encode (shine) at the slot
rate, in 64 KB windows, so a 44.1 kHz stereo download plays exactly like the
vanilla track it replaced. Slots that cannot be parsed fall back to 32 kHz mono,
which is what the shipping stations use. The screen shows the decision
("44.1 kHz Stereo -> 32 kHz Mono, converted automatically") and the advanced row
lets you force a format for modded APKs. Because conversion changes the output
size, the estimate is marked approximate (`oswEstimate` reports
`approximate=1`).

Android 11+ hides `Android/data`, so the app asks once for the game's `files`
folder through the system picker; nothing needs root, Shizuku or AML.

## Two ways to get your music into the game

| | **Radio Studio** (vanilla `.osw`) | **Custom Radio** (AML plugin) |
|---|---|---|
| Needs root | no | no |
| Needs AndroidModLoader | **no** | yes |
| Works on a stock APK | **yes** | only with the AML build |
| What it does | rebuilds a shipping station so its music slots are yours, keeping DJ speech and jingles | adds an extra station driven by `gtt_radio.ini` |
| Where the audio lives | inside the game's own `.osw` + `.osw.idx` | a folder the game can read (e.g. `/sdcard/Music/...`) |
| Storage cost | one copy of the selected tracks | one copy in that folder |
| Reversible | yes — *Restore original radio* | yes — delete `gtt_radio.ini` |
| Status | **works now** | needs the AML runtime installed |

Start with Radio Studio: it is the path that works on an untouched Play Store
install.

## Roadmap

| Milestone | Scope | Status |
|---|---|---|
| **M1** | `gtt-core`: surgical STORE-ZIP/OBB patcher, `.osw`/`.osw.idx` reader + writer, CLI, tests | done |
| **M2** | `gtt-radio-plugin`: AML C++ custom radio station (`gtt_radio.ini`) | done |
| **M3** | `app-android`: Kotlin + Compose UI, JNI bridge, no-root station install | done |
| **M4** | Local AML + CLEO patcher, bundled-APK splitter | planned |
| **M5** | Mod manager with `IMG` archive and `texdb` texture handling | planned |
| **GTTDesk** | Desktop UI on top of `gtt-core` (same C ABI, no Android) | planned |

## Game assets

**This repository contains no game assets and never will.** You need your own
legally obtained copy of the game to use the tools on its data files. The
repository only contains source code, documentation and synthetic test data
generated at build time.

## Build and test in one screen

```sh
# gtt-core: library, CLI, tests
cmake -S gtt-core -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j && ctest --test-dir build --output-on-failure

# gtt-core with AddressSanitizer + UndefinedBehaviorSanitizer
cmake -S gtt-core -B build-asan -DCMAKE_BUILD_TYPE=Debug \
      -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
      -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"
cmake --build build-asan -j && ctest --test-dir build-asan --output-on-failure

# gtt-radio-plugin: host tests + the AML .so
cmake -S gtt-radio-plugin -B build-plugin -DCMAKE_BUILD_TYPE=Release
cmake --build build-plugin -j && ctest --test-dir build-plugin --output-on-failure

# app-android: unit tests + debug APK
cd app-android && ./gradlew testDebugUnitTest assembleDebug
```

Contributor details (toolchain, translations, regenerating the wordmark) are in
[`CONTRIBUTING.md`](CONTRIBUTING.md); the rules an agent or a human must not break
are in [`AGENTS.md`](AGENTS.md).

## Support

GTTDroid is free software under the GPL and always will be. If it saved you a
reinstall, you can [buy me a coffee](https://www.buymeacoffee.com/gttdroid) —
never required, always appreciated.

## Documentation

* [`gtt-core/docs/OSW_FORMAT.md`](gtt-core/docs/OSW_FORMAT.md) — verified `.osw` /
  `.osw.idx` binary layout.
* [`gtt-core/docs/ZIP_OBB.md`](gtt-core/docs/ZIP_OBB.md) — what the ZIP patcher
  does and does not support.

## Third-party code

`gtt-core` vendors two unmodified third-party file sets -- minimp3 (CC0) for
decoding and shine (LGPL-2.0-or-later) for encoding -- both only used by the
audio converter. Versions, upstream links and why those licenses are compatible
with GPL-3.0 are in [`gtt-core/third_party/NOTICE.md`](gtt-core/third_party/NOTICE.md).

The `GTT` wordmark and the launcher icon are outlines traced from **Chomsky**
(SIL OFL 1.1) by `tools/gen_logo.py`; no font binary is shipped or needed. See
[`THIRD_PARTY.md`](THIRD_PARTY.md).

## License

GPL-3.0-or-later. See [`LICENSE`](LICENSE) for the full GPLv3 text.
