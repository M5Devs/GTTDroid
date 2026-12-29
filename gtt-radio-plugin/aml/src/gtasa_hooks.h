/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_GTASA_HOOKS_H
#define GTTRADIO_GTASA_HOOKS_H

namespace gtasa {

enum class GameVersion {
  kUnknown = 0,
  kV200Arm32,
  kV210Arm32,
  kV210Arm64,
};

enum class HookResult {
  kInstalled = 0,
  kDisabledUnverified, /* offsets not verified yet: standalone player only */
  kUnsupportedVersion,
  kMissingLibrary,
};

const char* VersionName(GameVersion version);
const char* ResultName(HookResult result);

/* Reads the package version through AML; never guesses. */
GameVersion DetectVersion(void* aml);

/*
 * Installs the in-game radio hooks. Returns kDisabledUnverified unless a
 * profile is explicitly marked verified, which is the case for every version
 * today: no libGTASA.so offset is invented or hard-coded.
 */
HookResult TryInstall(void* aml, void* logger);

}  // namespace gtasa

#endif /* GTTRADIO_GTASA_HOOKS_H */
