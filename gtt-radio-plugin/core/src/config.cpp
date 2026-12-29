/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/config.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace gttradio {
namespace {

constexpr const char* kSectionStation = "station";
constexpr const char* kSectionFolder = "folder";
constexpr const char* kSectionPlayback = "playback";
constexpr const char* kSectionControls = "controls";
constexpr const char* kSectionHooks = "hooks";

void AddWarning(std::vector<std::string>* warnings, const std::string& text) {
  if (warnings == nullptr || warnings->size() >= 200) {
    return;
  }
  warnings->push_back(text);
}

int ReadInt(const Ini& ini, const char* section, const char* key, int fallback,
            int min_value, int max_value,
            std::vector<std::string>* warnings) {
  if (!ini.Has(section, key)) {
    return fallback;
  }
  std::string raw = Ini::Trim(ini.Get(section, key, std::string()));
  long long parsed = ini.GetInt(section, key, fallback, min_value, max_value);
  std::string expected = std::to_string(parsed);
  if (raw != expected) {
    AddWarning(warnings, std::string("gtt_radio.ini: [") + section + "] " + key +
                             "='" + raw + "' is not a number in " +
                             std::to_string(min_value) + ".." +
                             std::to_string(max_value) + ", using " +
                             std::to_string(parsed));
  }
  return static_cast<int>(parsed);
}

bool ReadFile(const std::string& path, std::string* out, std::string* error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    if (error != nullptr) {
      *error = "cannot open " + path;
    }
    return false;
  }
  std::ostringstream buffer;
  buffer << in.rdbuf();
  if (in.bad()) {
    if (error != nullptr) {
      *error = "cannot read " + path;
    }
    return false;
  }
  *out = buffer.str();
  return true;
}

bool WriteFileAtomic(const std::string& path, const std::string& text,
                     std::string* error) {
  std::filesystem::path target(path);
  std::filesystem::path temp = target;
  temp += ".tmp";

  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) {
      if (error != nullptr) {
        *error = "cannot write " + temp.string();
      }
      return false;
    }
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.flush();
    if (!out) {
      if (error != nullptr) {
        *error = "short write on " + temp.string();
      }
      out.close();
      std::error_code ignored;
      std::filesystem::remove(temp, ignored);
      return false;
    }
  }

  std::error_code ec;
  std::filesystem::rename(temp, target, ec);
  if (ec) {
    /* Windows refuses to replace an existing file with rename(). */
    std::error_code ignored;
    std::filesystem::remove(target, ignored);
    ec.clear();
    std::filesystem::rename(temp, target, ec);
  }
  if (ec) {
    if (error != nullptr) {
      *error = "cannot replace " + path + ": " + ec.message();
    }
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
    return false;
  }
  return true;
}

}  // namespace

const char* StationModeName(StationMode mode) {
  return mode == StationMode::kReplace ? "replace" : "custom";
}

bool StationModeFromString(std::string_view text, StationMode* out) {
  std::string value = Ini::LowerAscii(Ini::Trim(text));
  if (value == "replace" || value == "vanilla" || value == "osw") {
    if (out != nullptr) {
      *out = StationMode::kReplace;
    }
    return true;
  }
  if (value == "custom" || value == "folder" || value == "plugin") {
    if (out != nullptr) {
      *out = StationMode::kCustom;
    }
    return true;
  }
  return false;
}

void ApplyConfig(Ini* ini, const StationConfig& config) {
  ini->Set(kSectionStation, "name", config.station_name);
  ini->Set(kSectionStation, "icon", config.icon);
  ini->Set(kSectionStation, "volume", std::to_string(config.volume));
  ini->Set(kSectionStation, "mode", StationModeName(config.mode));
  ini->Set(kSectionStation, "enabled", config.enabled ? "1" : "0");
  ini->Set(kSectionStation, "autostart", config.autostart ? "1" : "0");

  ini->Set(kSectionFolder, "path", config.folder);
  ini->Set(kSectionFolder, "recursive", config.recursive ? "1" : "0");
  ini->Set(kSectionFolder, "include_mp3", config.include_mp3 ? "1" : "0");
  ini->Set(kSectionFolder, "include_wav", config.include_wav ? "1" : "0");
  ini->Set(kSectionFolder, "include_ogg", config.include_ogg ? "1" : "0");
  ini->Set(kSectionFolder, "skip_hidden", config.skip_hidden ? "1" : "0");
  ini->Set(kSectionFolder, "min_bytes", std::to_string(config.min_file_bytes));

  /* Keep the legacy shuffle flag authoritative when the mode is left default. */
  PlaybackMode mode = config.playback_mode;
  if (mode == PlaybackMode::kRandom && !config.shuffle) {
    mode = PlaybackMode::kSequential;
  }
  ini->Set(kSectionPlayback, "mode", PlaybackModeName(mode));
  ini->Set(kSectionPlayback, "shuffle",
           mode == PlaybackMode::kRandom ? "1" : "0");
  ini->Set(kSectionPlayback, "loop", config.loop ? "1" : "0");
  ini->Set(kSectionPlayback, "seed", std::to_string(config.shuffle_seed));

  ini->Set(kSectionControls, "skip", config.allow_skip ? "1" : "0");
  ini->Set(kSectionControls, "prev", config.allow_prev ? "1" : "0");
  ini->Set(kSectionControls, "dialog", config.show_controls ? "1" : "0");

  ini->Set(kSectionPlayback, "backend", config.audio_backend);

  ini->Set(kSectionHooks, "enable", config.hooks_enabled ? "1" : "0");
  ini->Set(kSectionHooks, "mute_game_radio",
           config.mute_game_radio ? "1" : "0");
  ini->Set(kSectionHooks, "follow_game_volume",
           config.follow_game_volume ? "1" : "0");
}

StationConfig ConfigFromIni(const Ini& ini,
                            std::vector<std::string>* warnings) {
  StationConfig config;

  config.station_name =
      Ini::Trim(ini.Get(kSectionStation, "name", config.station_name));
  if (config.station_name.empty()) {
    config.station_name = "GTT Radio";
    AddWarning(warnings, "gtt_radio.ini: station name is empty, using default");
  }
  config.icon = Ini::Trim(ini.Get(kSectionStation, "icon", std::string()));
  config.volume = ReadInt(ini, kSectionStation, "volume", config.volume, 0, 100,
                          warnings);

  std::string mode_text = Ini::Trim(ini.Get(kSectionStation, "mode", "custom"));
  if (!StationModeFromString(mode_text, &config.mode)) {
    AddWarning(warnings, "gtt_radio.ini: unknown mode '" + mode_text +
                             "', using custom");
    config.mode = StationMode::kCustom;
  }
  config.enabled = ini.GetBool(kSectionStation, "enabled", config.enabled);
  config.autostart = ini.GetBool(kSectionStation, "autostart", config.autostart);

  config.folder = Ini::Trim(ini.Get(kSectionFolder, "path", std::string()));
  config.recursive = ini.GetBool(kSectionFolder, "recursive", config.recursive);
  config.include_mp3 =
      ini.GetBool(kSectionFolder, "include_mp3", config.include_mp3);
  config.include_wav =
      ini.GetBool(kSectionFolder, "include_wav", config.include_wav);
  config.include_ogg =
      ini.GetBool(kSectionFolder, "include_ogg", config.include_ogg);
  config.skip_hidden =
      ini.GetBool(kSectionFolder, "skip_hidden", config.skip_hidden);
  config.min_file_bytes = ReadInt(ini, kSectionFolder, "min_bytes",
                                  config.min_file_bytes, 0, 1 << 20, warnings);

  PlaybackMode mode = config.playback_mode;
  const std::string playback_text = Ini::Trim(ini.Get(kSectionPlayback, "mode", ""));
  if (!playback_text.empty()) {
    if (!PlaybackModeFromString(playback_text, &mode)) {
      AddWarning(warnings, "gtt_radio.ini: unknown playback mode '" + playback_text +
                               "', using random");
      mode = PlaybackMode::kRandom;
    }
  } else {
    /* Older configs only had [playback] shuffle=0/1. */
    mode = ini.GetBool(kSectionPlayback, "shuffle", true)
               ? PlaybackMode::kRandom
               : PlaybackMode::kSequential;
  }
  config.playback_mode = mode;
  config.shuffle = mode == PlaybackMode::kRandom;
  config.loop = ini.GetBool(kSectionPlayback, "loop", config.loop);
  config.shuffle_seed = static_cast<unsigned int>(
      ReadInt(ini, kSectionPlayback, "seed", 0, 0, 0x7FFFFFFF, warnings));

  config.allow_skip = ini.GetBool(kSectionControls, "skip", config.allow_skip);
  config.allow_prev = ini.GetBool(kSectionControls, "prev", config.allow_prev);
  config.show_controls =
      ini.GetBool(kSectionControls, "dialog", config.show_controls);

  const std::string backend =
      Ini::Trim(ini.Get(kSectionPlayback, "backend", config.audio_backend));
  if (backend == "auto" || backend == "opensl" || backend == "amlaudio") {
    config.audio_backend = backend;
  } else {
    AddWarning(warnings, "gtt_radio.ini: unknown audio backend '" + backend +
                             "', using auto");
    config.audio_backend = "auto";
  }

  config.hooks_enabled =
      ini.GetBool(kSectionHooks, "enable", config.hooks_enabled);
  config.mute_game_radio =
      ini.GetBool(kSectionHooks, "mute_game_radio", config.mute_game_radio);
  config.follow_game_volume = ini.GetBool(kSectionHooks, "follow_game_volume",
                                          config.follow_game_volume);

  return config;
}

std::string ConfigToIniText(const StationConfig& config) {
  Ini ini;
  ApplyConfig(&ini, config);
  return ini.Serialize();
}

bool LoadConfigFile(const std::string& path, StationConfig* out,
                    std::vector<std::string>* warnings, std::string* error) {
  if (out == nullptr) {
    if (error != nullptr) {
      *error = "null output";
    }
    return false;
  }
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    *out = StationConfig();
    AddWarning(warnings, "gtt_radio.ini not found, using defaults");
    return true;
  }
  std::string text;
  if (!ReadFile(path, &text, error)) {
    *out = StationConfig();
    return false;
  }
  Ini ini = Ini::Parse(text, warnings);
  *out = ConfigFromIni(ini, warnings);
  return true;
}

bool SaveConfigFile(const std::string& path, const StationConfig& config,
                    std::string* error) {
  std::string text;
  std::error_code ec;
  if (std::filesystem::exists(path, ec)) {
    std::string existing;
    std::string read_error;
    if (ReadFile(path, &existing, &read_error)) {
      text = existing;
    }
  }
  Ini ini = Ini::Parse(text, nullptr);
  ApplyConfig(&ini, config);
  return WriteFileAtomic(path, ini.Serialize(), error);
}

bool EnsureConfigFile(const std::string& path, StationConfig* out,
                      std::vector<std::string>* warnings, std::string* error) {
  std::error_code ec;
  if (std::filesystem::exists(path, ec)) {
    return LoadConfigFile(path, out, warnings, error);
  }
  if (out == nullptr) {
    if (error != nullptr) {
      *error = "null output";
    }
    return false;
  }
  *out = StationConfig();
  if (!SaveConfigFile(path, *out, error)) {
    return false;
  }
  AddWarning(warnings, "gtt_radio.ini created with defaults");
  return true;
}

}  // namespace gttradio
