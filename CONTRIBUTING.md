# Contributing to GTTDroid

Thanks for helping. This file covers the mechanics — how to build, test, add a
translation and regenerate the artwork. The engineering rules that must not be
broken (portability, streaming, no false success, licensing) live in
[`AGENTS.md`](AGENTS.md).

## Ground rules

* GPL-3.0-or-later. Every new source file starts with the SPDX header:
  ```c
  /*
   * GTTDroid - <component>
   * Copyright (C) 2026 GTTDroid contributors
   *
   * SPDX-License-Identifier: GPL-3.0-or-later
   */
  ```
* **No game assets.** Do not commit anything extracted from GTA: SA, and do not
  write a test that needs a real `.obb` or `.osw` — build a synthetic one.
* Keep `gtt-core/` free of Android, JNI and JVM dependencies.
* Small, focused pull requests. One behaviour change per PR, with the test that
  proves it.

## 1. `gtt-core` (C11 / C++17)

Requirements: CMake ≥ 3.16, a C11 compiler and a C++17 compiler.

```sh
cmake -S gtt-core -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Release with warnings as errors — what CI runs:

```sh
cmake -S gtt-core -B build -DCMAKE_BUILD_TYPE=Release -DGTT_WARNINGS_AS_ERRORS=ON
cmake --build build -j && ctest --test-dir build --output-on-failure
```

AddressSanitizer + UndefinedBehaviorSanitizer (also in CI):

```sh
cmake -S gtt-core -B build-asan -DCMAKE_BUILD_TYPE=Debug \
      -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -g" \
      -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -g"
cmake --build build-asan -j
ASAN_OPTIONS=detect_leaks=1 ctest --test-dir build-asan --output-on-failure
```

A leak or an out-of-bounds read fails the ASan run, so a test that allocates a
stream must close it — that is exactly how a 48-byte leak was caught before.

Adding a test: drop `test_<name>.c` into `gtt-core/tests/`, register it in
`gtt-core/tests/CMakeLists.txt` with `add_test(...)`, and assert on real
behaviour (round-trip bytes, CRCs, sizes) rather than on log text.

The CLI is the fastest way to reproduce a bug:

```sh
./build/gtt-cli osw apply GENRL.osw - ./my-music out.osw
./build/gtt-cli osw profile out.osw out.osw.idx
```

## 2. `gtt-radio-plugin` (AML, C++)

```sh
cmake -S gtt-radio-plugin -B build-plugin -DCMAKE_BUILD_TYPE=Release
cmake --build build-plugin -j
ctest --test-dir build-plugin --output-on-failure
```

The host tests cover the `gtt_radio.ini` parser and the station logic without a
device. Anything touching `libGTASA.so` offsets needs a verified symbol table
(see `AGENTS.md`, rule 3) and a note in the plugin docs.

## 3. `app-android` (Kotlin + Compose)

Requirements: JDK 17 or 21, Android SDK with platform 35, build-tools 35.0.0,
NDK 27.2.12479018 and CMake 3.22.1 (`local.properties` points at the SDK).

```sh
cd app-android
./gradlew testDebugUnitTest     # JVM unit tests
./gradlew assembleDebug         # debug APK with both ABIs
```

The JVM tests cover the pure logic — string parity, BiDi helpers, storage
decisions, the estimate parser, the revert marker — so they run in a second and
need no device. Native code is compiled by `assembleDebug`.

Instrumented tests and a device run are not part of CI; if you change the
install path, say in the pull request what you tested on which phone and
Android version.

### Adding a UI string

1. Add the key to `app-android/app/src/main/res/values/strings.xml`.
2. Add the same key to `values-ar/strings.xml` **in the same commit**.
3. Keep the placeholders identical (`%1$s`, `%2$d`, …) — `StringParityTest`
   compares them and fails the build when they differ.
4. Wrap anything technical (path, `.osw`, version, size) that sits inside
   Arabic text with `ltr()`.

## 4. Adding a translation

The app ships English (`values/`) and Arabic (`values-ar/`). A new locale is a
new resource folder — no code change is needed, because every screen reads
`R.string.*`:

```sh
cd app-android/app/src/main/res
cp -r values-ar values-ru      # or values-pt-rBR, values-in, values-hi, ...
# translate the <string> values, keep the name="" attributes and placeholders
```

Notes:

* Use the Android qualifier form: `values-pt-rBR`, `values-in` (Indonesian),
  `values-ru`, `values-fr`, `values-es`, `values-tr`, `values-hi`.
* Arabic is RTL; for other RTL languages (Hebrew `values-iw`, Persian
  `values-fa`, Urdu `values-ur`) the same BiDi rules apply — use `ltr()` for
  paths and file names.
* `StringParityTest` compares `values/` against `values-ar/` only. If you add a
  locale, extend that test with the new folder so the keys cannot drift.
* Mark a partially finished catalog with `translatable="false"` on nothing —
  instead, leave the untranslated keys out and let Android fall back to English;
  the parity test is the guard against *missing* keys in the two reference
  catalogs.

## 5. Regenerating the wordmark and the icon

Everything the app ships as artwork (`docs/assets/gtt_logo.svg`, the adaptive
icon layers, the API 21–25 bitmap fallbacks and the in-app mark) is generated, never
hand-drawn:

```sh
python3 -m venv /tmp/logoenv
/tmp/logoenv/bin/pip install fonttools pillow
/tmp/logoenv/bin/python tools/gen_logo.py --previews
```

* `--face chomsky` (default) picks the face; the four SIL OFL faces are pinned
  by URL and SHA-256 in the script.
* `--compare` renders a four-way sheet into `build/logo/` without touching the
  shipped files.
* The font is downloaded to `build/logo/` and never committed — only the
  outlines it produced are checked in.

After regenerating, run `./gradlew assembleDebug` and look at the About screen
and the launcher icon on a 360 dp device before opening the pull request.

## 6. Commits and pull requests

* Present tense, one line of intent, then the detail that a reviewer needs
  (what was broken, what the numbers were).
* Reference the issue or the milestone (`M1`, `M2`, …) when it applies.
* CI must be green: `gtt-core` Release / Debug / ASan+UBSan,
  `gtt-radio-plugin` host tests, `app-android` unit tests + APK.
