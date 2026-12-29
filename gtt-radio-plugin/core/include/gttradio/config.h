/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_CONFIG_H
#define GTTRADIO_CONFIG_H

#include <string>

#include "gttradio/playback.h"
#include <vector>

#include "gttradio/ini.h"

namespace gttradio {

/* What the station does once the game runs it. */
enum class StationMode {
  kReplace = 0, /* take over an existing radio slot (needs verified hooks) */
  kCustom = 1,  /* extra station played through the AML audio interface   */
};

const char* StationModeName(StationMode mode);
bool StationModeFromString(std::string_view text, StationMode* out);

/*
 * Contents of gtt_radio.ini. Defaults are what the app writes on first run.
 * Paths are plain filesystem paths (the plugin never sees SAF URIs).
 */
struct StationConfig {
  std::string station_name = "GTT Radio";
  std::string folder;
  std::string icon;
  int volume = 80; /* 0..100 */
  StationMode mode = StationMode::kCustom;
  bool enabled = true;
  bool autostart = true;

  bool recursive = true;
  bool include_mp3 = true;
  bool include_wav = true;
  bool include_ogg = true;
  bool skip_hidden = true;
  int min_file_bytes = 512;

  bool shuffle = true; /* mirrors playback_mode == random */
  PlaybackMode playback_mode = PlaybackMode::kRandom;
  bool loop = true;
  unsigned int shuffle_seed = 0; /* 0 = derive a seed at runtime */

  /* Consumed by the game-hook adapter once a verified build exists. */
  bool allow_skip = true;
  bool allow_prev = true;
  bool show_controls = false;

  /* "auto" (OpenSL ES first, then AMLAudio), "opensl" or "amlaudio". */
  std::string audio_backend = "auto";

  /* In-game integration; see docs/SA_200_HOOKS.md (SA 2.00 armeabi-v7a). */
  bool hooks_enabled = true;
  bool mute_game_radio = true;
  bool follow_game_volume = true;
};

/* Fills the known keys of an existing document, keeping unknown entries. */
void ApplyConfig(Ini* ini, const StationConfig& config);

/* Reads the known keys, clamping and warning about invalid values. */
StationConfig ConfigFromIni(const Ini& ini,
                            std::vector<std::string>* warnings = nullptr);

std::string ConfigToIniText(const StationConfig& config);

/*
 * Loads path (missing file = defaults + warning). Never fails for a missing
 * file; parse errors are reported through warnings and defaults are used.
 */
bool LoadConfigFile(const std::string& path, StationConfig* out,
                    std::vector<std::string>* warnings,
                    std::string* error = nullptr);

/* Writes atomically (path.tmp + rename), preserving unknown keys/comments. */
bool SaveConfigFile(const std::string& path, const StationConfig& config,
                    std::string* error = nullptr);

/* Creates the file with defaults when it does not exist. */
bool EnsureConfigFile(const std::string& path, StationConfig* out,
                      std::vector<std::string>* warnings,
                      std::string* error = nullptr);

}  // namespace gttradio

#endif /* GTTRADIO_CONFIG_H */
