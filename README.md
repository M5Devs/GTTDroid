# GTTDroid — Grand Theft Toolkit for Android

GTTDroid is a modding toolkit for the Android releases of *Grand Theft Auto: San Andreas*
(and, later, other titles). It is split into small, independently useful pieces so the
heavy lifting can be shared by an Android UI, a desktop UI and command-line users.

| Component | Milestone | Status | Description |
|---|---|---|---|
| [`gtt-core`](gtt-core/) | M1 | **this repository** | Portable C11/C++17 library: surgical STORE-ZIP/OBB patcher and `.osw` audio archive packer/unpacker. No Android/JNI dependencies. |
| [`gtt-radio-plugin`](gtt-radio-plugin/) | M2 | placeholder | Custom radio station plugin (AML / C++). |
| [`app-android`](app-android/) | M3 | placeholder | Kotlin + Jetpack Compose UI with a thin JNI bridge over `gtt-core`. |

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
gtt-cli osw pack   ./GENRL GENRL.osw            # --all keeps non sound_/track_ files
gtt-cli osw unpack GENRL.osw GENRL.osw.idx ./GENRL-out   # --force overwrites

# misc
gtt-cli crc32 assets.obb
```

## Game assets

**This repository contains no game assets and never will.** You need your own
legally obtained copy of the game to use the tools on its data files. The
repository only contains source code, documentation and synthetic test data
generated at build time.

## Documentation

* [`gtt-core/docs/OSW_FORMAT.md`](gtt-core/docs/OSW_FORMAT.md) — verified `.osw` /
  `.osw.idx` binary layout.
* [`gtt-core/docs/ZIP_OBB.md`](gtt-core/docs/ZIP_OBB.md) — what the ZIP patcher
  does and does not support.

## License

GPL-3.0-or-later. See [`LICENSE`](LICENSE) for the full GPLv3 text.
