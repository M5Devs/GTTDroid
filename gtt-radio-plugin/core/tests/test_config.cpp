/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/config.h"

#include <string>
#include <vector>

#include "test_util.h"

using namespace gttradio;

void AddConfigTests(gtttest::Suite* suite) {
  suite->Add("config/defaults are sane", []() {
    StationConfig config;
    CHECK_EQ(config.station_name, std::string("GTT Radio"));
    CHECK_EQ(config.volume, 80);
    CHECK(config.shuffle);
    CHECK(config.enabled);
    CHECK(config.autostart);
    CHECK(config.mode == StationMode::kCustom);
  });

  suite->Add("config/full roundtrip including arabic text", []() {
    StationConfig config;
    config.station_name = "راديو مهربان";
    config.folder = "/sdcard/Music/Mahraganat";
    config.icon = "/sdcard/Pictures/radio icon.png";
    config.volume = 55;
    config.shuffle = false;
    config.playback_mode = PlaybackMode::kRadio;
    config.enabled = false;
    config.autostart = false;
    config.recursive = false;
    config.include_wav = false;
    config.min_file_bytes = 1024;
    config.shuffle_seed = 12345;
    config.mode = StationMode::kReplace;
    config.allow_skip = false;
    config.show_controls = true;

    const std::string text = ConfigToIniText(config);
    Ini ini = Ini::Parse(text);
    StationConfig parsed = ConfigFromIni(ini);
    CHECK_EQ(parsed.station_name, config.station_name);
    CHECK_EQ(parsed.folder, config.folder);
    CHECK_EQ(parsed.icon, config.icon);
    CHECK_EQ(parsed.volume, 55);
    CHECK(!parsed.shuffle);
    CHECK(parsed.playback_mode == PlaybackMode::kRadio);
    CHECK(!parsed.enabled);
    CHECK(!parsed.autostart);
    CHECK(!parsed.recursive);
    CHECK(!parsed.include_wav);
    CHECK_EQ(parsed.min_file_bytes, 1024);
    CHECK_EQ(parsed.shuffle_seed, 12345u);
    CHECK(parsed.mode == StationMode::kReplace);
    CHECK(!parsed.allow_skip);
    CHECK(parsed.allow_prev);
    CHECK(parsed.show_controls);
  });

  suite->Add("config/invalid values are clamped with warnings", []() {
    Ini ini = Ini::Parse(
        "[station]\nvolume=900\nmode=weird\nname=\n"
        "[folder]\nmin_bytes=99999999\n");
    std::vector<std::string> warnings;
    StationConfig config = ConfigFromIni(ini, &warnings);
    CHECK_EQ(config.volume, 100);
    CHECK(config.mode == StationMode::kCustom);
    CHECK_EQ(config.station_name, std::string("GTT Radio"));
    CHECK_EQ(config.min_file_bytes, 1 << 20);
    CHECK(warnings.size() >= 3u);
  });

  suite->Add("config/playback mode fallbacks", []() {
    Ini legacy = Ini::Parse("[playback]\nshuffle=0\n");
    std::vector<std::string> warnings;
    StationConfig from_legacy = ConfigFromIni(legacy, &warnings);
    CHECK(from_legacy.playback_mode == PlaybackMode::kSequential);
    CHECK(!from_legacy.shuffle);

    Ini unknown = Ini::Parse("[playback]\nmode=warp\n");
    warnings.clear();
    StationConfig from_unknown = ConfigFromIni(unknown, &warnings);
    CHECK(from_unknown.playback_mode == PlaybackMode::kRandom);
    CHECK(warnings.size() >= 1u);

    StationConfig only_shuffle;
    only_shuffle.shuffle = false;
    const Ini written = Ini::Parse(ConfigToIniText(only_shuffle));
    CHECK_EQ(written.Get("playback", "mode", ""), std::string("sequential"));
  });

  suite->Add("config/mode synonyms", []() {
    StationMode mode = StationMode::kCustom;
    CHECK(StationModeFromString("REPLACE", &mode));
    CHECK(mode == StationMode::kReplace);
    CHECK(StationModeFromString(" folder ", &mode));
    CHECK(mode == StationMode::kCustom);
    CHECK(!StationModeFromString("nope", &mode));
  });

  suite->Add("config/missing file loads defaults", []() {
    gtttest::TempDir dir("config-missing");
    StationConfig config;
    std::vector<std::string> warnings;
    std::string error;
    const bool ok = LoadConfigFile((dir.path() / "gtt_radio.ini").string(),
                                   &config, &warnings, &error);
    CHECK(ok);
    CHECK_EQ(config.station_name, std::string("GTT Radio"));
    CHECK(!warnings.empty());
    CHECK(error.empty());
  });

  suite->Add("config/save preserves unknown keys and comments", []() {
    gtttest::TempDir dir("config-save");
    const auto path = dir.path() / "gtt_radio.ini";
    gtttest::WriteFile(path,
                       "; user note\n"
                       "[station]\n"
                       "name=Old\n"
                       "future_key=keep-me\n"
                       "[extra]\n"
                       "hello=world\n");

    StationConfig config;
    config.station_name = "New Name";
    config.volume = 42;
    std::string error;
    CHECK(SaveConfigFile(path.string(), config, &error));
    CHECK(error.empty());

    const std::string text = gtttest::ReadFile(path);
    CHECK(text.find("; user note") != std::string::npos);
    CHECK(text.find("future_key=keep-me") != std::string::npos);
    CHECK(text.find("hello=world") != std::string::npos);
    CHECK(text.find("name=New Name") != std::string::npos);
    CHECK(text.find("volume=42") != std::string::npos);

    StationConfig reloaded;
    CHECK(LoadConfigFile(path.string(), &reloaded, nullptr, &error));
    CHECK_EQ(reloaded.station_name, std::string("New Name"));
    CHECK_EQ(reloaded.volume, 42);
  });

  suite->Add("config/ensure creates defaults once", []() {
    gtttest::TempDir dir("config-ensure");
    const auto path = dir.path() / "gtt_radio.ini";
    StationConfig config;
    std::string error;
    CHECK(EnsureConfigFile(path.string(), &config, nullptr, &error));
    CHECK(std::filesystem::exists(path));

    const std::string first = gtttest::ReadFile(path);
    config.station_name = "Edited";
    CHECK(SaveConfigFile(path.string(), config, &error));
    StationConfig again;
    CHECK(EnsureConfigFile(path.string(), &again, nullptr, &error));
    CHECK_EQ(again.station_name, std::string("Edited"));
    CHECK(gtttest::ReadFile(path) != first);
  });

  suite->Add("config/utf8 station name survives file write", []() {
    gtttest::TempDir dir("config-utf8");
    const auto path = dir.path() / "gtt_radio.ini";
    StationConfig config;
    config.station_name = "محطة الشارع";
    config.folder = "/sdcard/موسيقى";
    std::string error;
    CHECK(SaveConfigFile(path.string(), config, &error));
    StationConfig loaded;
    CHECK(LoadConfigFile(path.string(), &loaded, nullptr, &error));
    CHECK_EQ(loaded.station_name, config.station_name);
    CHECK_EQ(loaded.folder, config.folder);
  });

  suite->Add("config/audio backend and hook flags round-trip", []() {
    gtttest::TempDir dir("config-backend");
    const auto path = dir.path() / "gtt_radio.ini";
    StationConfig config;
    config.audio_backend = "opensl";
    config.hooks_enabled = false;
    config.mute_game_radio = false;
    config.follow_game_volume = false;
    std::string error;
    CHECK(SaveConfigFile(path.string(), config, &error));

    StationConfig loaded;
    CHECK(LoadConfigFile(path.string(), &loaded, nullptr, &error));
    CHECK_EQ(loaded.audio_backend, std::string("opensl"));
    CHECK_EQ(loaded.hooks_enabled, false);
    CHECK_EQ(loaded.mute_game_radio, false);
    CHECK_EQ(loaded.follow_game_volume, false);
  });

  suite->Add("config/unknown backend falls back to auto with a warning", []() {
    gtttest::TempDir dir("config-backend-bad");
    const auto path = dir.path() / "gtt_radio.ini";
    std::string error;
    gtttest::WriteFile(path, "[playback]\nbackend=ffmpeg\n");
    std::vector<std::string> warnings;
    StationConfig loaded;
    CHECK(LoadConfigFile(path.string(), &loaded, &warnings, &error));
    CHECK_EQ(loaded.audio_backend, std::string("auto"));
    CHECK_EQ(warnings.size(), static_cast<std::size_t>(1));
  });

  suite->Add("config/hook flags default to enabled", []() {
    StationConfig defaults;
    CHECK_EQ(defaults.hooks_enabled, true);
    CHECK_EQ(defaults.mute_game_radio, true);
    CHECK_EQ(defaults.follow_game_volume, true);
    CHECK_EQ(defaults.audio_backend, std::string("auto"));
  });
}
