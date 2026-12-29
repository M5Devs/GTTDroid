# Installing GTTDroid Custom Radio (AML plugin)

The plugin plays a folder of `.mp3` / `.wav` / `.ogg` files as a radio station
inside GTA: San Andreas Mobile through
[AndroidModLoader](https://github.com/RusJJ/AndroidModLoader) (AML). No `.osw`
or OBB repacking is involved: the folder stays on your SD card and you can add
or remove songs at any time.

> **No game assets are shipped.** You need your own legally obtained copy of
> GTA: San Andreas Mobile.

## Requirements

* GTA: San Andreas Mobile `com.rockstargames.gtasa`, version **2.00** or
  **2.10** (ARM).
* AndroidModLoader **1.5.0 or newer** installed and working.
* A mod that provides AML's documented audio interface `"AMLAudio"` (AML 1.5.0
  ships `IAudio`; audio provider mods register it). Without it the plugin still
  loads, scans and writes its config, but playback is disabled with a clear
  log line instead of crashing the game.
* Android 7.0+ (API 24+), `armeabi-v7a` or `arm64-v8a`.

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

[controls]
skip=1
prev=1
dialog=0                    ; 1 = show a Next/Prev/Stop dialog at start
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
| 2.00 | armeabi-v7a | Standalone folder player (radio hooks unverified) |
| 2.10 | armeabi-v7a | Standalone folder player (radio hooks unverified) |
| 2.10 | arm64-v8a | Standalone folder player (radio hooks unverified) |

`aml/src/gtasa_hooks.cpp` contains **no invented `libGTASA.so` offsets**. Every
profile is marked unverified and the plugin never calls AML's hooking APIs until
someone verifies the addresses for an exact game build (the file documents the
procedure). In the meantime the station plays through AML's documented
`AMLAudio` interface, which is what makes the folder audible without touching
the game binary.

`mode=replace` (taking over a vanilla radio slot) is reserved for the verified
hook adapter; it behaves like `custom` until then.

## Troubleshooting

* `adb logcat -s "GTT Radio"` shows configuration, scan results and playback
  errors.
* "no audio backend (AMLAudio) available": install/enable an AML audio provider
  mod. The plugin retries automatically when the interface appears
  (`OnInterfaceAdded`).
* "no playable .mp3/.wav/.ogg files": check `[folder] path`, the extension
  toggles and `min_bytes`.
* Files under `Android/data` are not visible to some file managers on Android
  11+; use the GTTDroid app or a file manager with "All files access".

## Uninstall

Delete the plugin `.so` from the mods folder. Optionally delete
`gtt_radio.ini`. Nothing else is written outside the log.
