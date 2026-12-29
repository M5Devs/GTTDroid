# gtt-radio-plugin — Custom Folder Radio (M2)

An [AndroidModLoader](https://github.com/RusJJ/AndroidModLoader) (AML) plugin for
GTA: San Andreas Mobile that turns any folder of audio files into a radio
station, plus a portable C++17 core that the GTTDroid app reuses.

```
/sdcard/Music/Mahraganat/  ->  gtt_radio.ini  ->  AML plugin  ->  OpenSL ES + minimp3
       (your .mp3 files)       (station config)     (this mod)      (device audio)
```

No `.osw` or OBB repacking: songs stay in a normal folder and can be changed at
any time. The station name, folder, icon, volume and playback mode are written
once by the GTTDroid app (or by hand) into `gtt_radio.ini`.

## Playback modes and change detection

`[playback] mode=` accepts the three classic GTA: SA PC modes:

| Mode | Behaviour |
|---|---|
| `random` | Reshuffles the folder every cycle (default) |
| `sequential` | File order, loops |
| `radio` | Joins mid-playlist like a live station, then loops |

`gttradio::Manifest` stores `name`, `size` and `mtime_ms` per file next to the
config (`gtt_radio.manifest`). `RescanFolder()` returns the scan plus a
`ManifestDiff` (`added`, `removed`, `modified`), and the plugin only rebuilds
the playlist when the diff is non-empty. The same C++ API powers the app's
"Scan & Update Radio" banner, so neither side re-probes or repacks an unchanged
folder.

## Status

| Part | State |
|---|---|
| `core/` portable playlist + config library | complete, unit-tested on Linux (58 cases / 413 checks) |
| `aml/` AML adapter (32/64-bit `.so`) | complete, cross-compiled with NDK 27 for `armeabi-v7a` + `arm64-v8a` |
| MP3 playback (OpenSL ES + minimp3, no external mod) | complete, ~50 KB of buffers, streaming decode |
| `.wav` / `.ogg` playback | through AML `"AMLAudio"` when an audio provider mod is installed |
| In-game radio on **SA 2.00 `armeabi-v7a`** | complete: start/stop, station switching, pause/resume, volume follow |
| In-game radio on 2.10 | not enabled; standalone player only (version-gated) |

### How the 2.00 integration works

`aml/src/gtasa_hooks.cpp` hooks ten `CAudioEngine` functions **by mangled symbol
name** resolved at load with `aml->GetSym()` — there is not a single hard-coded
`libGTASA.so` address in the plugin. The hook path is only installed when the
game reports version `2.00`, the build is 32-bit (`armeabi-v7a`) and the
required symbols resolved; every other build logs the reason and keeps the
standalone player. Every symbol cites its open-source reference in
[`docs/SA_200_HOOKS.md`](docs/SA_200_HOOKS.md).

What you get on 2.00: the folder starts when the car radio starts, the radio
wheel switches tracks, the pause menu pauses the stream, leaving the vehicle
stops it, and the volume follows the game's music slider. The vanilla station
is muted while yours plays (`[hooks] mute_game_radio=1`).

The HUD station name is **not** replaced: that needs a frontend text hook no
verified 2.00 reference exposes, so it is deliberately not guessed.

## Layout

```
core/                     pure C++17, no AML/Android headers
  include/gttradio/       ini, config, scanner, manifest, playlist, player, paths
  src/                    implementation
  tests/                  ctest suite (58 cases / 413 checks)
aml/                      AML adapter
  include/mod/            vendored AML 1.5.0 headers (MIT, see README there)
  src/main.cpp            MYMOD entry points, config load, scan, toasts, dialog
  src/aml_audio_output.*  IAudioOutput over AML "AMLAudio" (wav/ogg, optional)
  src/opensl_output.*     IAudioOutput over OpenSL ES + minimp3 (mp3, built in)
  src/backend_router.h    picks OpenSL for .mp3, AMLAudio otherwise
  src/gtasa_hooks.*       SA 2.00 symbol hooks (see docs/SA_200_HOOKS.md)
  third_party/minimp3/    CC0 MP3 decoder, vendored header
  Android.mk              ndk-build (armeabi-v7a + arm64-v8a)
  Application.mk
  CMakeLists.txt          NDK CMake alternative
docs/INSTALL.md           install paths, config format, supported versions
docs/SA_200_HOOKS.md      symbol table, gates, on-device checklist
```

## Build

Host library + tests (Linux/macOS, no Android tools needed):

```sh
cmake -S gtt-radio-plugin -B build-radio -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-radio
ctest --test-dir build-radio --output-on-failure
```

Sanitizers:

```sh
cmake -S gtt-radio-plugin -B build-radio-asan -G Ninja \
      -DCMAKE_BUILD_TYPE=Debug -DGTT_RADIO_SANITIZE=ON
cmake --build build-radio-asan && ctest --test-dir build-radio-asan
```

AML plugin with ndk-build:

```sh
cd gtt-radio-plugin/aml
$NDK/ndk-build NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=Android.mk \
               NDK_APPLICATION_MK=Application.mk
# libs/armeabi-v7a/libgttradio.so, libs/arm64-v8a/libgttradio64.so
```

or with NDK CMake:

```sh
cmake -S gtt-radio-plugin/aml -B build-aml \
      -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
      -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-21
cmake --build build-aml
```

## Using it

See [`docs/INSTALL.md`](docs/INSTALL.md) for the exact mod paths
(`/sdcard/Android/data/com.rockstargames.gtasa/mods/`), the full
`gtt_radio.ini` reference and troubleshooting.

## Design notes

* **Streaming, low RAM.** `AmlAudioOutput` uses `IAudio::LoadStreamFromFile`
  (decoded while playing) and only falls back to `LoadFromFile` when the
  provider cannot stream.
* **Clean failure.** Missing `AMLAudio`, missing `libGTASA.so`, unknown game
  version and empty folders all produce a log line and no crash; playback is
  retried when `"AMLAudio"` appears later (`OnInterfaceAdded`).
* **Deterministic shuffle.** Seeded Fisher-Yates with a new cycle order that
  never starts with the track that just finished.
* **Config safety.** INI rewrite is atomic (`.tmp` + rename) and preserves
  comments and unknown keys, so future versions and user notes survive.

## Licensing

GPL-3.0-or-later. The vendored AML headers are MIT (compatible); see
`aml/include/mod/README.md` and `aml/include/mod/LICENSE.MIT`.
