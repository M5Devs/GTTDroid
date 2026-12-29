/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Game integration status
 * =======================
 *
 * Everything this file would need to touch inside libGTASA.so is an
 * undocumented address. Inventing one crashes the game, so every profile
 * below is marked `verified = false` and carries zeros. The plugin therefore
 * runs in standalone-player mode (AML "AMLAudio") until a profile is filled
 * in and verified by a human on the exact APK build.
 *
 * How to verify a profile (repeat per version/ABI):
 *   1. Record the libGTASA.so MD5 of the exact game build (AML: FileMD5).
 *   2. Locate the frontend radio update routine that copies the active
 *      station name/logo into the radio widget, and the routine that starts
 *      a station's stream. Both must be identified from symbols (if the
 *      build keeps them) or by reverse engineering that specific build.
 *   3. Write the offsets into the profile, set `verified = true`, and test on
 *      a device with a backup of the save data.
 *   4. Keep the MD5 next to the offsets so a future game update is detected
 *      instead of silently patching the wrong function.
 *
 * Until then `TryInstall()` never calls aml->Hook()/PatchMemory().
 */

#include "gtasa_hooks.h"

#include <cstring>

#include <mod/amlmod.h>
#include <mod/logger.h>

namespace gtasa {
namespace {

struct HookProfile {
  GameVersion version;
  const char* name;
  bool verified;

  /*
   * TODO(verify-offset) GTA SA 2.00 (armeabi-v7a):
   *   radio_frontend_update - function that refreshes the radio station UI.
   *   radio_station_start   - function that starts streaming a station.
   *   lib_md5               - MD5 of the exact libGTASA.so this applies to.
   * All three are 0/empty on purpose.
   */
  /* TODO(verify-offset) GTA SA 2.10 (armeabi-v7a): same three values. */
  /* TODO(verify-offset) GTA SA 2.10 (arm64-v8a): same three values. */
  unsigned long radio_frontend_update;
  unsigned long radio_station_start;
  const char* lib_md5;
};

constexpr HookProfile kProfiles[] = {
    {GameVersion::kV200Arm32, "GTA SA 2.00 armeabi-v7a", false, 0, 0, ""},
    {GameVersion::kV210Arm32, "GTA SA 2.10 armeabi-v7a", false, 0, 0, ""},
    {GameVersion::kV210Arm64, "GTA SA 2.10 arm64-v8a", false, 0, 0, ""},
};

const HookProfile* FindProfile(GameVersion version) {
  for (const HookProfile& profile : kProfiles) {
    if (profile.version == version) {
      return &profile;
    }
  }
  return nullptr;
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
    case HookResult::kDisabledUnverified:
      return "disabled (offsets unverified)";
    case HookResult::kUnsupportedVersion:
      return "unsupported game version";
    case HookResult::kMissingLibrary:
      return "libGTASA.so not loaded";
    default:
      return "unknown";
  }
}

GameVersion DetectVersion(void* aml_pointer) {
  IAML* aml = static_cast<IAML*>(aml_pointer);
  if (aml == nullptr) {
    return GameVersion::kUnknown;
  }
  const char* version = aml->GetAppVersionName();
  if (version == nullptr) {
    return GameVersion::kUnknown;
  }
#if defined(AML64)
  constexpr bool is64 = true;
#else
  constexpr bool is64 = false;
#endif
  if (std::strncmp(version, "2.00", 4) == 0) {
    return is64 ? GameVersion::kUnknown : GameVersion::kV200Arm32;
  }
  if (std::strncmp(version, "2.10", 4) == 0) {
    return is64 ? GameVersion::kV210Arm64 : GameVersion::kV210Arm32;
  }
  return GameVersion::kUnknown;
}

HookResult TryInstall(void* aml_pointer, void* logger_pointer) {
  IAML* aml = static_cast<IAML*>(aml_pointer);
  Logger* logger = static_cast<Logger*>(logger_pointer);
  if (aml == nullptr) {
    return HookResult::kMissingLibrary;
  }
  const uintptr_t lib = aml->GetLib("libGTASA.so");
  if (lib == 0) {
    if (logger != nullptr) {
      logger->Error("libGTASA.so is not loaded; radio hooks are unavailable");
    }
    return HookResult::kMissingLibrary;
  }

  const GameVersion version = DetectVersion(aml);
  if (version == GameVersion::kUnknown) {
    if (logger != nullptr) {
      logger->Print(LogP_Warn,
                    "unsupported game version '%s'; radio hooks stay off",
                    aml->GetAppVersionName());
    }
    return HookResult::kUnsupportedVersion;
  }

  const HookProfile* profile = FindProfile(version);
  if (profile == nullptr || !profile->verified) {
    if (logger != nullptr) {
      logger->Print(LogP_Warn,
                    "no verified libGTASA.so offsets for %s yet; running the "
                    "standalone folder player instead (see gtasa_hooks.cpp)",
                    VersionName(version));
    }
    return HookResult::kDisabledUnverified;
  }

  /*
   * Reached only after a profile is verified with real offsets. Keep the
   * actual aml->Hook()/PatchMemory() calls here so the rest of the plugin
   * stays free of game-specific code.
   */
  return HookResult::kDisabledUnverified;
}

}  // namespace gtasa
