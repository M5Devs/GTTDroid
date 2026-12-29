/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * GTA: San Andreas Mobile 2.00 (armeabi-v7a) radio adapter.
 *
 * Symbols, not offsets
 * ====================
 * Every function below is resolved with aml->GetSym(handle, "<mangled name>")
 * at load time. The names come from aml-psdk, the AML plugin SDK generated
 * from the shipped Android binary:
 *
 *   https://github.com/AndroidModLoader/aml-psdk
 *   aml-psdk/game_sa/audio/AudioEngine.h
 *
 * Each entry below cites the exact line so a reviewer can re-check it, and
 * docs/SA_200_HOOKS.md repeats the table with the same references. Nothing
 * here contains an address: a symbol that fails to resolve disables only the
 * feature that depends on it, and a non-2.00 build never installs a hook.
 *
 * Calling convention
 * ==================
 * ARM32 thiscall passes `this` in r0 and the remaining arguments in r1..r3,
 * so a plain C function whose first parameter is the object pointer matches
 * the callee exactly. `orig_*` is the trampoline AML hands back.
 */

#include "gtasa_hooks.h"

#include <cstdio>
#include <cstring>

#include <mod/amlmod.h>
#include <mod/logger.h>

namespace gtasa {
namespace {

#if defined(__arm__)
constexpr bool kArm32 = true;
#else
constexpr bool kArm32 = false;
#endif

/* aml-psdk/game_sa/audio/AudioEngine.h:35 */
constexpr const char* kSymService = "_ZN12CAudioEngine7ServiceEv";
/* aml-psdk/game_sa/audio/AudioEngine.h:93 */
constexpr const char* kSymIsRadioOn = "_ZN12CAudioEngine9IsRadioOnEv";
/* aml-psdk/game_sa/audio/AudioEngine.h:103 */
constexpr const char* kSymIsVehicleRadioActive =
    "_ZN12CAudioEngine20IsVehicleRadioActiveEv";
/* aml-psdk/game_sa/audio/AudioEngine.h:77 */
constexpr const char* kSymStartRadio = "_ZN12CAudioEngine10StartRadioEaa";
/* aml-psdk/game_sa/audio/AudioEngine.h:83 */
constexpr const char* kSymRetuneRadio = "_ZN12CAudioEngine11RetuneRadioEa";
/* aml-psdk/game_sa/audio/AudioEngine.h:81 */
constexpr const char* kSymStopRadio =
    "_ZN12CAudioEngine9StopRadioEP21tVehicleAudioSettingsh";
/* aml-psdk/game_sa/audio/AudioEngine.h:168 */
constexpr const char* kSymPauseAllSounds = "_ZN12CAudioEngine14PauseAllSoundsEv";
/* aml-psdk/game_sa/audio/AudioEngine.h:169 */
constexpr const char* kSymResumeAllSounds =
    "_ZN12CAudioEngine15ResumeAllSoundsEv";
/* aml-psdk/game_sa/audio/AudioEngine.h:45 */
constexpr const char* kSymSetMusicMasterVolume =
    "_ZN12CAudioEngine20SetMusicMasterVolumeEa";
/* aml-psdk/game_sa/audio/AudioEngine.h:102 */
constexpr const char* kSymCurrentStation =
    "_ZN12CAudioEngine24GetCurrentRadioStationIDEv";

/* --- ARM32 thiscall signatures (this in r0, see the file header) --------- */
using ServiceFn = void (*)(void* self);
using BoolFn = unsigned char (*)(void* self);
using SignedCharFn = signed char (*)(void* self);
using StartRadioFn = void (*)(void* self, signed char station, signed char arg);
using RetuneRadioFn = void (*)(void* self, signed char station);
using StopRadioFn = void (*)(void* self, void* settings, unsigned char arg);
using VoidFn = void (*)(void* self);
using SetVolumeFn = void (*)(void* self, signed char volume);

struct Symbols {
  void* service = nullptr;
  void* is_radio_on = nullptr;
  void* is_vehicle_radio_active = nullptr;
  void* start_radio = nullptr;
  void* retune_radio = nullptr;
  void* stop_radio = nullptr;
  void* pause_all_sounds = nullptr;
  void* resume_all_sounds = nullptr;
  void* set_music_master_volume = nullptr;
  void* current_station = nullptr;
};

struct State {
  Symbols syms;
  RadioCallbacks callbacks{};
  void* engine = nullptr; /* `this` of CAudioEngine, learned in a hook */
  bool installed = false;
  bool radio_on = false;
  bool muted = false;
  int game_volume = 100; /* SA default music volume until the game tells us */
};

State g_state;

ServiceFn orig_service = nullptr;
StartRadioFn orig_start_radio = nullptr;
RetuneRadioFn orig_retune_radio = nullptr;
StopRadioFn orig_stop_radio = nullptr;
VoidFn orig_pause_all = nullptr;
VoidFn orig_resume_all = nullptr;
SetVolumeFn orig_set_volume = nullptr;

void NotifyRadioOn(int station) {
  if (g_state.callbacks.on_radio_start != nullptr) {
    g_state.callbacks.on_radio_start(station);
  }
}

void NotifyRadioOff() {
  if (g_state.callbacks.on_radio_stop != nullptr) {
    g_state.callbacks.on_radio_stop();
  }
}

bool IsRadioOn(void* self) {
  return g_state.syms.is_radio_on != nullptr &&
         reinterpret_cast<BoolFn>(g_state.syms.is_radio_on)(self) != 0;
}

bool IsVehicleRadioActive(void* self) {
  if (g_state.syms.is_vehicle_radio_active == nullptr) {
    return true; /* without the symbol fall back to IsRadioOn() alone */
  }
  return reinterpret_cast<BoolFn>(g_state.syms.is_vehicle_radio_active)(self) != 0;
}

int CurrentStation(void* self) {
  if (g_state.syms.current_station == nullptr) {
    return -1;
  }
  return static_cast<int>(
      reinterpret_cast<SignedCharFn>(g_state.syms.current_station)(self));
}

void Hook_Service(void* self) {
  if (orig_service != nullptr) {
    orig_service(self);
  }
  if (self == nullptr) {
    return;
  }
  g_state.engine = self;
  const bool on = IsRadioOn(self) && IsVehicleRadioActive(self);
  if (on != g_state.radio_on) {
    g_state.radio_on = on;
    if (on) {
      NotifyRadioOn(CurrentStation(self));
    } else {
      NotifyRadioOff();
    }
  }
}

void Hook_StartRadio(void* self, signed char station, signed char arg) {
  if (orig_start_radio != nullptr) {
    orig_start_radio(self, station, arg);
  }
  if (self != nullptr) {
    g_state.engine = self;
  }
  g_state.radio_on = true;
  NotifyRadioOn(station);
}

void Hook_RetuneRadio(void* self, signed char station) {
  if (orig_retune_radio != nullptr) {
    orig_retune_radio(self, station);
  }
  if (self != nullptr) {
    g_state.engine = self;
  }
  NotifyRadioOn(station);
}

void Hook_StopRadio(void* self, void* settings, unsigned char arg) {
  if (orig_stop_radio != nullptr) {
    orig_stop_radio(self, settings, arg);
  }
  if (g_state.radio_on) {
    g_state.radio_on = false;
    NotifyRadioOff();
  }
}

void Hook_PauseAllSounds(void* self) {
  if (orig_pause_all != nullptr) {
    orig_pause_all(self);
  }
  if (g_state.callbacks.on_pause != nullptr) {
    g_state.callbacks.on_pause();
  }
}

void Hook_ResumeAllSounds(void* self) {
  if (orig_resume_all != nullptr) {
    orig_resume_all(self);
  }
  if (g_state.callbacks.on_resume != nullptr) {
    g_state.callbacks.on_resume();
  }
}

void Hook_SetMusicMasterVolume(void* self, signed char volume) {
  if (self != nullptr) {
    g_state.engine = self;
  }
  g_state.game_volume = volume < 0 ? 0 : static_cast<int>(volume);
  const signed char applied = g_state.muted ? 0 : volume;
  if (orig_set_volume != nullptr) {
    orig_set_volume(self, applied);
  }
  if (g_state.callbacks.on_game_volume != nullptr) {
    g_state.callbacks.on_game_volume(g_state.game_volume);
  }
}

}  // namespace

const char* VersionName(GameVersion version) {
  switch (version) {
    case GameVersion::kV200Arm32:
      return "2.00 armeabi-v7a";
    case GameVersion::kV210Arm32:
      return "2.10 armeabi-v7a";
    case GameVersion::kV210Arm64:
      return "2.10 arm64-v8a";
    case GameVersion::kUnknown:
    default:
      return "unknown";
  }
}

const char* ResultName(HookResult result) {
  switch (result) {
    case HookResult::kInstalled:
      return "installed";
    case HookResult::kDisabled:
      return "disabled in config";
    case HookResult::kUnsupportedAbi:
      return "unsupported ABI (2.00 hooks are armeabi-v7a only)";
    case HookResult::kUnsupportedVersion:
      return "unsupported game version";
    case HookResult::kSymbolsMissing:
    default:
      return "required symbols missing";
  }
}

GameVersion DetectVersion(void* aml_ptr) {
  auto* aml = static_cast<IAML*>(aml_ptr);
  if (aml == nullptr) {
    return GameVersion::kUnknown;
  }
  const char* name = aml->GetAppVersionName();
  if (name == nullptr) {
    return GameVersion::kUnknown;
  }
  if (std::strcmp(name, "2.00") == 0 || std::strcmp(name, "2.0") == 0) {
    return kArm32 ? GameVersion::kV200Arm32 : GameVersion::kUnknown;
  }
  if (std::strncmp(name, "2.1", 3) == 0) {
    return kArm32 ? GameVersion::kV210Arm32 : GameVersion::kV210Arm64;
  }
  return GameVersion::kUnknown;
}

bool Installed() { return g_state.installed; }

HookResult Install(void* aml_ptr, void* logger_ptr,
                   const RadioCallbacks& callbacks) {
  auto* aml = static_cast<IAML*>(aml_ptr);
  auto* log = static_cast<Logger*>(logger_ptr);
  if (aml == nullptr || log == nullptr) {
    return HookResult::kSymbolsMissing;
  }
  g_state.callbacks = callbacks;
  if (g_state.installed) {
    return HookResult::kInstalled;
  }
  if (!kArm32) {
    log->Info("hooks: %s", ResultName(HookResult::kUnsupportedAbi));
    return HookResult::kUnsupportedAbi;
  }

  const GameVersion version = DetectVersion(aml_ptr);
  log->Info("game version: %s", VersionName(version));
  if (version != GameVersion::kV200Arm32) {
    log->Info("hooks: %s, standalone player only",
              ResultName(HookResult::kUnsupportedVersion));
    return HookResult::kUnsupportedVersion;
  }

  void* handle = reinterpret_cast<void*>(aml->GetLib("libGTASA.so"));
  if (handle == nullptr) {
    log->Error("hooks: libGTASA.so is not loaded");
    return HookResult::kSymbolsMissing;
  }

  Symbols& s = g_state.syms;
  s.service = reinterpret_cast<void*>(aml->GetSym(handle, kSymService));
  s.is_radio_on = reinterpret_cast<void*>(aml->GetSym(handle, kSymIsRadioOn));
  s.is_vehicle_radio_active =
      reinterpret_cast<void*>(aml->GetSym(handle, kSymIsVehicleRadioActive));
  s.start_radio = reinterpret_cast<void*>(aml->GetSym(handle, kSymStartRadio));
  s.retune_radio = reinterpret_cast<void*>(aml->GetSym(handle, kSymRetuneRadio));
  s.stop_radio = reinterpret_cast<void*>(aml->GetSym(handle, kSymStopRadio));
  s.pause_all_sounds =
      reinterpret_cast<void*>(aml->GetSym(handle, kSymPauseAllSounds));
  s.resume_all_sounds =
      reinterpret_cast<void*>(aml->GetSym(handle, kSymResumeAllSounds));
  s.set_music_master_volume =
      reinterpret_cast<void*>(aml->GetSym(handle, kSymSetMusicMasterVolume));
  s.current_station =
      reinterpret_cast<void*>(aml->GetSym(handle, kSymCurrentStation));

  if (s.service == nullptr || s.is_radio_on == nullptr) {
    log->Error("hooks: required symbols missing (Service=%p, IsRadioOn=%p)",
               s.service, s.is_radio_on);
    return HookResult::kSymbolsMissing;
  }

  const auto warn_missing = [log](void* address, const char* name) {
    if (address == nullptr) {
      log->Print(LogP_Warn, "hooks: %s not exported, feature disabled", name);
    }
  };
  warn_missing(s.is_vehicle_radio_active, "IsVehicleRadioActive");
  warn_missing(s.start_radio, "StartRadio");
  warn_missing(s.retune_radio, "RetuneRadio");
  warn_missing(s.stop_radio, "StopRadio");
  warn_missing(s.pause_all_sounds, "PauseAllSounds");
  warn_missing(s.resume_all_sounds, "ResumeAllSounds");
  warn_missing(s.set_music_master_volume, "SetMusicMasterVolume");
  warn_missing(s.current_station, "GetCurrentRadioStationID");

  if (!aml->Hook(s.service, reinterpret_cast<void*>(&Hook_Service),
                 reinterpret_cast<void**>(&orig_service))) {
    log->Error("hooks: CAudioEngine::Service could not be hooked");
    return HookResult::kSymbolsMissing;
  }
  if (s.start_radio != nullptr) {
    aml->Hook(s.start_radio, reinterpret_cast<void*>(&Hook_StartRadio),
              reinterpret_cast<void**>(&orig_start_radio));
  }
  if (s.retune_radio != nullptr) {
    aml->Hook(s.retune_radio, reinterpret_cast<void*>(&Hook_RetuneRadio),
              reinterpret_cast<void**>(&orig_retune_radio));
  }
  if (s.stop_radio != nullptr) {
    aml->Hook(s.stop_radio, reinterpret_cast<void*>(&Hook_StopRadio),
              reinterpret_cast<void**>(&orig_stop_radio));
  }
  if (s.pause_all_sounds != nullptr) {
    aml->Hook(s.pause_all_sounds, reinterpret_cast<void*>(&Hook_PauseAllSounds),
              reinterpret_cast<void**>(&orig_pause_all));
  }
  if (s.resume_all_sounds != nullptr) {
    aml->Hook(s.resume_all_sounds,
              reinterpret_cast<void*>(&Hook_ResumeAllSounds),
              reinterpret_cast<void**>(&orig_resume_all));
  }
  if (s.set_music_master_volume != nullptr) {
    aml->Hook(s.set_music_master_volume,
              reinterpret_cast<void*>(&Hook_SetMusicMasterVolume),
              reinterpret_cast<void**>(&orig_set_volume));
  }

  g_state.installed = true;
  log->Info("hooks: installed for SA 2.00 armeabi-v7a");
  return HookResult::kInstalled;
}

void SetGameRadioMuted(bool muted) {
  if (!g_state.installed || g_state.syms.set_music_master_volume == nullptr ||
      g_state.engine == nullptr || g_state.muted == muted) {
    return;
  }
  g_state.muted = muted;
  const signed char applied =
      muted ? static_cast<signed char>(0)
            : static_cast<signed char>(g_state.game_volume);
  reinterpret_cast<SetVolumeFn>(g_state.syms.set_music_master_volume)(
      g_state.engine, applied);
}

}  // namespace gtasa
