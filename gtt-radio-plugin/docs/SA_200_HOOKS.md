# GTA: SA 2.00 hooks (`armeabi-v7a`)

This document records exactly what `aml/src/gtasa_hooks.cpp` hooks, where each
symbol comes from, and what the plugin does when a symbol or a build does not
match. It is the reference a reviewer should read before touching that file.

Target build: **GTA: San Andreas Mobile 2.00, `armeabi-v7a`** (Android 10,
tested on an Oppo A15). 2.10 builds stay on the standalone player path.

## 1. Safety gates

`gtasa::Install()` walks the gates below in order and stops at the first one
that fails. Nothing is patched before all of them pass.

| # | Gate | Failure result | What happens |
|---|---|---|---|
| 1 | `[hooks] enable=1` in `gtt_radio.ini` | `kDisabled` | no hook is installed |
| 2 | 32-bit build (`__arm__`) | `kUnsupportedAbi` | no hook is installed |
| 3 | `aml->GetAppVersionName()` is `"2.00"` or `"2.0"` | `kUnsupportedVersion` | standalone player only |
| 4 | `libGTASA.so` handle from `aml->GetLib()` | `kSymbolsMissing` | standalone player only |
| 5 | `CAudioEngine::Service` **and** `CAudioEngine::IsRadioOn` resolve | `kSymbolsMissing` | no hook is installed |
| 6 | `aml->Hook()` accepts `CAudioEngine::Service` | `kSymbolsMissing` | no hook is installed |

Optional symbols never fail the install: each one that does not resolve logs
`hooks: <name> not exported, feature disabled` and only its own feature is
turned off (for example no mute when `SetMusicMasterVolume` is missing).

**No address is ever written down.** Everything is a mangled symbol name
resolved through `aml->GetSym()` at load time, so a different build cannot be
patched by accident — it either exports the symbol or the hook is not installed.

## 2. Symbol table

Reference: [AndroidModLoader/aml-psdk](https://github.com/AndroidModLoader/aml-psdk),
file `aml-psdk/game_sa/audio/AudioEngine.h` (the AML plugin SDK generated from
the shipped Android `libGTASA.so`). The `DECL_*` macros in that SDK expand to
`aml->GetSym(GetMainLibrary(), "<name>")` (`aml-psdk/sdk_base.h:42,469-479`),
so the names below are exactly the strings the game binary exports.

| Mangled symbol | Function | psdk line | Required | Enables |
|---|---|---|---|---|
| `_ZN12CAudioEngine7ServiceEv` | `CAudioEngine::Service()` | 35 | yes | per-frame radio state polling |
| `_ZN12CAudioEngine9IsRadioOnEv` | `CAudioEngine::IsRadioOn()` | 93 | yes | start/stop detection |
| `_ZN12CAudioEngine20IsVehicleRadioActiveEv` | `CAudioEngine::IsVehicleRadioActive()` | 103 | no | "radio really audible" filter |
| `_ZN12CAudioEngine10StartRadioEaa` | `CAudioEngine::StartRadio(i8, i8)` | 77 | no | station switch on tune-in |
| `_ZN12CAudioEngine11RetuneRadioEa` | `CAudioEngine::RetuneRadio(i8)` | 83 | no | next/previous on station change |
| `_ZN12CAudioEngine9StopRadioEP21tVehicleAudioSettingsh` | `CAudioEngine::StopRadio(tVehicleAudioSettings*, u8)` | 81 | no | stop on radio off |
| `_ZN12CAudioEngine14PauseAllSoundsEv` | `CAudioEngine::PauseAllSounds()` | 168 | no | pause with the game |
| `_ZN12CAudioEngine15ResumeAllSoundsEv` | `CAudioEngine::ResumeAllSounds()` | 169 | no | resume with the game |
| `_ZN12CAudioEngine20SetMusicMasterVolumeEa` | `CAudioEngine::SetMusicMasterVolume(i8)` | 45 | no | mute vanilla radio + volume follow |
| `_ZN12CAudioEngine24GetCurrentRadioStationIDEv` | `CAudioEngine::GetCurrentRadioStationID()` | 102 | no | station id passed to the playlist |

The same names are used by other open-source AML projects, for example
`RusJJ/ReSAMP` (`patch/pad.cpp:397` resolves
`_ZN21CAEVehicleAudioEntity7ServiceEv` the same way), which confirms that
`GetSym()` resolves C++ member functions of `libGTASA.so` on Android.

Calling convention: ARM32 `thiscall` puts `this` in `r0` and the remaining
arguments in `r1..r3`, so the hooks are plain functions whose first parameter
is the `CAudioEngine*` and whose return type matches (`u8` for `IsRadioOn`).

## 3. Hook behaviour

| Hook | Order | Effect |
|---|---|---|
| `Service` | original first | calls `IsRadioOn() && IsVehicleRadioActive()`; on a false→true edge notifies `on_radio_start(station)`, on a true→false edge `on_radio_stop()` |
| `StartRadio` | original first | notifies `on_radio_start(station)`: first tune-in starts the folder, later tunes advance the playlist |
| `RetuneRadio` | original first | notifies `on_radio_start(station)` → next track |
| `StopRadio` | original first | notifies `on_radio_stop()` |
| `PauseAllSounds` | original first | notifies `on_pause()` → stream paused |
| `ResumeAllSounds` | original first | notifies `on_resume()` → stream resumed |
| `SetMusicMasterVolume` | value captured first | remembers the game's music volume, forwards `0` while muted, forwards the real value otherwise |

The original is always called first (except for the volume hook, which
substitutes the value), so the game's own state machine stays consistent: the
HUD station name, the save-game radio field and the "radio off after leaving
the vehicle" logic keep working.


## 4. Volume and mute

* `SetMusicMasterVolume` is hooked, so the plugin learns the game's music
  slider value (0..127) every time the game sets it. With
  `[hooks] follow_game_volume=1` the stream volume becomes
  `[station] volume / 100 * game_volume / 127`.
* Until the game calls that function once (first vehicle, options screen), the
  SA default of 100 is assumed and logged.
* With `[hooks] mute_game_radio=1` the plugin forwards volume `0` to the game
  while its own station plays and restores the real value when the radio stops.
  This is what stops the vanilla station from playing on top of your folder.
  Caveat: the master *music* volume is muted, so scripted mission music that
  plays while the radio is on is muted too. Set `mute_game_radio=0` if you
  prefer the vanilla station to be audible underneath.
* `SetGameRadioMuted()` is a no-op when the volume symbol did not resolve, so a
  build without it simply plays both tracks instead of crashing.

## 5. What is intentionally not hooked

* **HUD station name / icon.** Replacing the frontend radio widget text needs a
  verified hook on the frontend radio name renderer (`CFont`/
  `CRadioStationName`-style code) that no inspected open-source reference
  exposes for 2.00. It is therefore not implemented rather than guessed: the
  game keeps showing the vanilla station name while our folder plays.
* **The station table itself** (`CAERadioTrackManager` track loading) is not
  touched, so no `.osw`/OBB data is read or replaced by the plugin.
* **2.10 builds.** Same symbols are expected to exist, but the plugin keeps
  them on the standalone path until someone runs the on-device checklist below
  on a 2.10 APK. The guard is the version gate, not a build flag.

## 6. On-device checklist (2.00, armeabi-v7a)

1. `adb logcat -s "GTT Radio"` and start the game.
2. Expect `game version: 2.00 armeabi-v7a` and `hooks: installed for SA 2.00
   armeabi-v7a`. Any other line means the build was not touched (safe).
3. Enter a car with the radio on: the log shows `in-game radio start (station
   N)` and your first track plays; the vanilla station is silent when
   `mute_game_radio=1`.
4. Change station (radio wheel): `in-game radio start (station N+1)` and the
   next track of the folder plays.
5. Open the pause menu: `on_pause` pauses the stream; closing it resumes.
6. Leave the vehicle: `on_radio_stop`, stream stops, the game's music volume is
   restored.
7. Toggle the game's music slider in Options → Audio: the log prints the new
   value and the stream volume follows (`follow_game_volume=1`).

If step 2 prints `hooks: required symbols missing`, the APK is not the build
this adapter was verified against. Nothing was patched; send the log line.

## 7. Re-verifying after a game update

1. Install the new APK, run AML and open `adb logcat -s "GTT Radio"`.
2. Check `game version:` — a different version string disables the adapter.
3. If the version still reads `2.00`, the symbol gate is the verification: a
   missing symbol is logged by name and its hook is skipped.
4. Only after the checklist in section 6 passes should the version gate in
   `DetectVersion()` be widened to another build.
