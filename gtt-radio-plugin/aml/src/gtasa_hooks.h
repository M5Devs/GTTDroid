/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_GTASA_HOOKS_H
#define GTTRADIO_GTASA_HOOKS_H

/*
 * In-game integration for GTA: San Andreas Mobile 2.00 (armeabi-v7a).
 *
 * Every address this module touches is resolved at runtime through
 * aml->GetSym() with a mangled symbol name taken from a published open-source
 * reference (see docs/SA_200_HOOKS.md for the exact file/line of each one).
 * Nothing is hard-coded: a symbol that does not resolve simply disables the
 * feature that depends on it, and a game build that is not 2.00 never reaches
 * this code path.
 */

namespace gtasa {

enum class GameVersion {
  kUnknown = 0,
  kV200Arm32,
  kV210Arm32,
  kV210Arm64,
};

enum class HookResult {
  kInstalled = 0,       /* hooks live, radio is under our control */
  kDisabled,            /* [hooks] enable=0 in gtt_radio.ini */
  kUnsupportedAbi,      /* 64-bit build: the 2.00 adapter is 32-bit only */
  kUnsupportedVersion,  /* not SA 2.00: standalone player only */
  kSymbolsMissing,      /* 2.00 detected but a required symbol is absent */
};

const char* VersionName(GameVersion version);
const char* ResultName(HookResult result);

/* Reads the package version through AML; never guesses. */
GameVersion DetectVersion(void* aml);

struct RadioCallbacks {
  /* Radio turned on, or the player tuned to another station. */
  void (*on_radio_start)(int station);
  /* Radio off: vehicle left, station stopped, engine torn down. */
  void (*on_radio_stop)();
  /* Game paused or lost focus: pause our stream. */
  void (*on_pause)();
  /* Game resumed: continue where we were. */
  void (*on_resume)();
  /* SetMusicMasterVolume() observed; 0..127, the game's music slider. */
  void (*on_game_volume)(int volume);
};

/*
 * Installs the hooks. Returns kInstalled only when the build is 2.00
 * armeabi-v7a and CAudioEngine::Service + CAudioEngine::IsRadioOn resolved.
 * Any other outcome leaves the game untouched.
 */
HookResult Install(void* aml, void* logger, const RadioCallbacks& callbacks);

/* True once Install() returned kInstalled. */
bool Installed();

/*
 * Silences the vanilla station while ours plays (restores the game's own
 * music volume on false). No-op when the volume symbol is missing.
 */
void SetGameRadioMuted(bool muted);

}  // namespace gtasa

#endif /* GTTRADIO_GTASA_HOOKS_H */
