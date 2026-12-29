# Installing GTTDroid Custom Radio (AML plugin)

The plugin plays a folder of `.mp3` / `.wav` / `.ogg` files as a radio station
inside GTA: San Andreas Mobile through
[AndroidModLoader](https://github.com/RusJJ/AndroidModLoader) (AML). No `.osw`
or OBB repacking is involved: the folder stays on your SD card and you can add
or remove songs at any time.

> **No game assets are shipped.** You need your own legally obtained copy of
> GTA: San Andreas Mobile.

## Requirements

* GTA: San Andreas Mobile `com.rockstargames.gtasa`.
  * **2.00 `armeabi-v7a`** (the tested target, e.g. Oppo A15 on Android 10):
    full in-game integration — the folder becomes the car radio.
  * 2.10 (`armeabi-v7a` / `arm64-v8a`): standalone folder player, the in-game
    radio is left untouched (see `docs/SA_200_HOOKS.md`).
* AndroidModLoader **1.5.0 or newer** installed and working.
* Android 7.0+ (API 24+).
* **MP3 folders need nothing else**: playback uses the built-in OpenSL ES
  output and a bundled CC0 MP3 decoder (minimp3). `.wav` / `.ogg` playback
  still goes through AML's documented `"AMLAudio"` interface, so those formats
  need an AML audio provider mod; without one the plugin logs the skip and
  keeps playing the MP3s.

## Install

1. Build or obtain the plugin:
   * `libgttradio.so` for 32-bit (`armeabi-v7a`)
   * `libgttradio64.so` for 64-bit (`arm64-v8a`)
2. Copy the matching file into the game's AML mods folder:

   ```
   /sdcard/Android/data/com.rockstargames.gtasa/mods/
   ```

   (create `mods/` if it does not exist; `/sdcard/AMLMods/gtasa/` also works)
3. Start the game. AML loads the mod; the log tag is `GTT Radio`.

## Configure

The plugin reads `gtt_radio.ini` from the first of these that exists:

1. `/sdcard/Android/data/com.rockstargames.gtasa/mods/gtt_radio.ini`
2. `/sdcard/AMLMods/gtasa/gtt_radio.ini`
3. AML's config directory (`gtt_radio.ini`)

If none exists, the plugin creates one with defaults in the first location.
The GTTDroid Android app writes the same file for you (Custom Folder Radio
screen), including the station icon and volume.

```ini
[station]
name=Mahraganat FM          ; station name shown by GTTDroid
icon=/sdcard/Pictures/mahraganat.png
volume=80                   ; 0..100
mode=custom                 ; custom = folder player, replace = reserved
enabled=1
autostart=1

[folder]
path=/sdcard/Music/Mahraganat
recursive=1                 ; include sub-folders
include_mp3=1
include_wav=1
include_ogg=1
skip_hidden=1
min_bytes=512               ; smaller files are treated as broken

[playback]
mode=random                 ; random | sequential | radio (see below)
shuffle=1                   ; legacy alias: 1 = random, 0 = sequential
loop=1
seed=0                      ; 0 = pick a new order every launch
backend=auto                ; auto | opensl | amlaudio (auto = OpenSL for MP3)

[controls]
skip=1
prev=1
dialog=0                    ; 1 = show a Next/Prev/Stop dialog at start

[hooks]
enable=1                    ; 0 = never touch the game (standalone player)
mute_game_radio=1           ; silence the vanilla station while ours plays
follow_game_volume=1        ; scale our volume with the game's music slider
```

### Playback modes (classic GTA: SA PC modes)

| `mode` | Behaviour |
|---|---|
| `random` | Reshuffles the whole folder every cycle (default). |
| `sequential` | Plays the folder in file order and loops. |
| `radio` | Continuous station: starts at a random point in the list, then plays in order and loops, like tuning into a live broadcast. |

`shuffle=0/1` still works for old configs; `mode` wins when both are present.

### Change detection

Next to the config the plugin keeps `gtt_radio.manifest`, a tiny text snapshot
(`size`, `mtime_ms`, relative name per file). On game launch and whenever the
game comes back to the foreground it rescans the folder, compares the snapshot
and only rebuilds the playlist when something was added, removed or modified.
Unchanged folders cost one directory walk and no probing, which matters on
2-3 GB devices. Delete the manifest to force a full rebuild on the next launch.

Unknown keys and comments are preserved when the app or the plugin rewrites the
file, so you can keep your own notes in it.

## Game integration status

| Game build | ABI | Status |
|---|---|---|
| 2.00 | armeabi-v7a | **In-game radio**: station start/stop, tuning, pause/resume, volume follow (see below) |
| 2.10 | armeabi-v7a | Standalone folder player, game untouched |
| 2.10 | arm64-v8a | Standalone folder player, game untouched |

`aml/src/gtasa_hooks.cpp` contains **no hard-coded `libGTASA.so` address**. The
2.00 adapter resolves ten `CAudioEngine` functions by mangled symbol name with
`aml->GetSym()` and only installs hooks when the game reports version `2.00`,
the build is 32-bit and the required symbols resolved. Every symbol, its
open-source reference and the exact behaviour is documented in
[`SA_200_HOOKS.md`](SA_200_HOOKS.md). A different build is never patched: it
logs `hooks: unsupported game version` (or the missing symbol name) and runs
the standalone player instead.

### 2.00 in-game radio on Android 10 (step by step)

1. Install GTA: SA **2.00** (32-bit APK), AML, and copy
   `libgttradio.so` (armeabi-v7a) into
   `/sdcard/Android/data/com.rockstargames.gtasa/mods/`.
2. Put your tracks in a folder the game can read, e.g.
   `/sdcard/Music/GTT Radio`. On Android 10 both `/sdcard/Music` and the
   `Android/data` folder are reachable; if a file manager cannot see them, use
   the GTTDroid app or grant "All files access".
3. Start the game once and quit it: the plugin creates `gtt_radio.ini` next to
   the `.so`.
4. Edit the ini:

   ```ini
   [station]
   name=GTT Radio
   volume=80
   [folder]
   path=/sdcard/Music/GTT Radio
   [playback]
   mode=random
   [hooks]
   enable=1
   mute_game_radio=1
   follow_game_volume=1
   ```

5. Start the game, get in a car with the radio on. The vanilla station goes
   silent and your folder starts. The radio wheel (change station) switches to
   the next track, the pause menu pauses the music, leaving the car stops it.
6. Verify with `adb logcat -s "GTT Radio"`:
   `game version: 2.00 armeabi-v7a` then
   `hooks: installed for SA 2.00 armeabi-v7a`.

The HUD keeps showing the vanilla station name; replacing the frontend radio
text needs a hook that no verified 2.00 reference exposes, so it is not done
(see `SA_200_HOOKS.md`, section 5).

## Troubleshooting

* `adb logcat -s "GTT Radio"` shows configuration, scan results and playback
  errors.
* "no audio backend available (OpenSL ES failed, no AMLAudio)": the OpenSL ES
  engine could not be created (rare) and no AML audio provider is installed.
  MP3 playback normally needs neither.
* "hooks: unsupported game version": the APK is not 2.00; the folder still
  plays through the standalone player, the game is untouched.
* "hooks: required symbols missing" (2.00 only): the APK is a modified/other
  build. Nothing was patched; the standalone player is used.
* The vanilla station still plays on top of your folder: set
  `[hooks] mute_game_radio=1` (needs the 2.00 hook path) or lower
  `[station] volume`.
* "no playable .mp3/.wav/.ogg files": check `[folder] path`, the extension
  toggles and `min_bytes`.
* Files under `Android/data` are not visible to some file managers on Android
  11+; use the GTTDroid app or a file manager with "All files access".

## Uninstall

Delete the plugin `.so` from the mods folder. Optionally delete
`gtt_radio.ini`. Nothing else is written outside the log.
