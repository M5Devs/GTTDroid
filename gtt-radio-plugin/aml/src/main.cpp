/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * AML entry points. The plugin is deliberately thin: configuration, folder
 * scanning, manifest diffing and playback live in gtt-radio-plugin/core, this
 * file only wires them to AML's documented APIs (config paths, logger, toasts,
 * dialogs, lifecycle events and the optional "AMLAudio" interface).
 */

#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include <mod/amlmod.h>
#include <mod/logger.h>

#include "aml_audio_output.h"
#include "backend_router.h"
#include "gtasa_hooks.h"
#include "opensl_output.h"
#include "gttradio/config.h"
#include "gttradio/manifest.h"
#include "gttradio/paths.h"
#include "gttradio/player.h"
#include "gttradio/scanner.h"

MYMOD(net.gttdroid.radio, GTTDroid Custom Radio, 1.1, GTTDroid)
NEEDGAME(com.rockstargames.gtasa)

namespace {

gttradio::StationConfig g_config;
gttradio::Playlist g_playlist;
gttradio::Player g_player;
AmlAudioOutput g_amlaudio;
gttradio::OpenslAudioOutput g_opensl;
gttradio::BackendRouter g_output;
std::string g_config_path;
std::string g_manifest_path;
bool g_playback_started = false;
/* Last value the game asked for through SetMusicMasterVolume(), 0..127. */
int g_game_music_volume = 100;

std::string ResolveConfigPath() {
  std::vector<std::string> candidates;
  const char* data_root = aml->GetAndroidDataRootPath();
  if (data_root != nullptr && data_root[0] != '\0') {
    candidates.push_back(gttradio::JoinPath(
        gttradio::JoinPath(data_root, "mods"), "gtt_radio.ini"));
  }
  const char* internal_mods = aml->GetInternalModsPath();
  if (internal_mods != nullptr && internal_mods[0] != '\0') {
    candidates.push_back(gttradio::JoinPath(internal_mods, "gtt_radio.ini"));
  }
  const char* config_dir = aml->GetConfigPath();
  if (config_dir != nullptr && config_dir[0] != '\0') {
    candidates.push_back(gttradio::JoinPath(config_dir, "gtt_radio.ini"));
  }

  for (const std::string& candidate : candidates) {
    if (aml->FileExists(candidate.c_str())) {
      return candidate;
    }
  }
  if (!candidates.empty()) {
    const std::string dir = gttradio::DirName(candidates.front());
    if (!dir.empty()) {
      aml->CreateDirRecursive(dir.c_str());
    }
    return candidates.front();
  }
  return "gtt_radio.ini";
}

void LogWarnings(const std::vector<std::string>& warnings) {
  for (const std::string& warning : warnings) {
    logger->Print(LogP_Warn, "%s", warning.c_str());
  }
}

void ApplyVolume() {
  float scale = static_cast<float>(g_config.volume) / 100.0f;
  if (g_config.follow_game_volume && gtasa::Installed()) {
    int game = g_game_music_volume;
    if (game < 0) game = 0;
    if (game > 127) game = 127;
    scale *= static_cast<float>(game) / 127.0f;
  }
  g_player.SetVolume(scale);
}

gttradio::ScanOptions BuildScanOptions() {
  gttradio::ScanOptions options;
  options.recursive = g_config.recursive;
  options.include_mp3 = g_config.include_mp3;
  options.include_wav = g_config.include_wav;
  options.include_ogg = g_config.include_ogg;
  options.skip_hidden = g_config.skip_hidden;
  options.min_bytes = static_cast<std::uint64_t>(g_config.min_file_bytes);
  return options;
}

std::uint32_t PickSeed() {
  return g_config.shuffle_seed != 0
             ? g_config.shuffle_seed
             : static_cast<std::uint32_t>(std::time(nullptr));
}

bool StartPlayback() {
  if (!g_output.Available()) {
    logger->Error("no audio backend available (OpenSL ES failed, no AMLAudio)");
    return false;
  }
  if (!g_player.Start()) {
    logger->Error("playback failed: %s", g_player.LastError().c_str());
    return false;
  }
  g_playback_started = true;
  const gttradio::Track* track = g_player.Current();
  if (track != nullptr) {
    aml->ShowToast(true, "GTT Radio: %s", track->name.c_str());
  }
  return true;
}

/* --- in-game radio callbacks (game thread, SA 2.00 armeabi-v7a) --------- */

void OnHookRadioStart(int station) {
  if (!g_config.enabled) {
    return;
  }
  if (g_playback_started) {
    g_player.Resume();
    g_player.Next();
  } else if (!StartPlayback()) {
    return;
  }
  if (g_config.mute_game_radio) {
    gtasa::SetGameRadioMuted(true);
  }
  const gttradio::Track* track = g_player.Current();
  if (track != nullptr) {
    aml->ShowToast(false, "GTT Radio: %s", track->name.c_str());
  }
  logger->Info("in-game radio start (station %d)", station);
}

void OnHookRadioStop() {
  g_player.Stop();
  g_playback_started = false;
  gtasa::SetGameRadioMuted(false);
}

void OnHookPause() { g_player.Pause(); }

void OnHookResume() { g_player.Resume(); }

void OnHookGameVolume(int volume) {
  g_game_music_volume = volume;
  ApplyVolume();
}

/*
 * Cheap manifest diff. Rebuilds the playlist only when the folder actually
 * changed, so relaunching or resuming the game does not disturb playback on a
 * low-end device with a large library.
 */
bool RescanRadio(bool initial) {
  if (g_config.folder.empty()) {
    logger->Error("no folder configured in gtt_radio.ini ([folder] path)");
    return false;
  }

  gttradio::Manifest previous;
  bool have_previous = false;
  std::error_code ec;
  if (std::filesystem::exists(g_manifest_path, ec)) {
    std::vector<std::string> warnings;
    std::string error;
    if (previous.Load(g_manifest_path, &warnings, &error)) {
      have_previous = true;
    } else {
      logger->Print(LogP_Warn, "%s", error.c_str());
    }
    LogWarnings(warnings);
  }

  const gttradio::RescanResult rescan =
      gttradio::RescanFolder(g_config.folder,
                             have_previous ? &previous : nullptr,
                             BuildScanOptions());
  LogWarnings(rescan.scan.warnings);
  if (!rescan.ok) {
    logger->Error("%s", rescan.error.c_str());
    aml->ShowToast(true, "GTT Radio: %s", rescan.error.c_str());
    return false;
  }
  if (rescan.scan.tracks.empty()) {
    logger->Error("no playable .mp3/.wav/.ogg files in '%s'",
                  g_config.folder.c_str());
    aml->ShowToast(true, "GTT Radio: no audio files in the folder");
    return false;
  }

  if (have_previous && !rescan.Changed() && !g_playlist.Empty()) {
    logger->Info("radio folder unchanged (%zu tracks)",
                 rescan.scan.tracks.size());
    return true;
  }

  g_playlist.SetTracks(rescan.scan.tracks);
  g_playlist.SetMode(g_config.playback_mode, PickSeed());
  g_player.SetPlaylist(&g_playlist);
  g_player.SetOutput(&g_output);
  ApplyVolume();

  std::string error;
  if (!rescan.manifest.Save(g_manifest_path, &error)) {
    logger->Print(LogP_Warn, "manifest: %s", error.c_str());
  }

  const std::string summary =
      have_previous ? rescan.diff.Summary() : std::string("baseline");
  logger->Info("radio %s: %zu tracks, %llu bytes, mode=%s", summary.c_str(),
               rescan.scan.tracks.size(),
               static_cast<unsigned long long>(rescan.scan.total_bytes),
               gttradio::PlaybackModeName(g_playlist.Mode()));
  if (!initial) {
    aml->ShowToast(false, "GTT Radio: %s", summary.c_str());
  }
  return true;
}

void OnControlsChoice(int index, void* data) {
  (void)data;
  switch (index) {
    case 0:
      if (g_config.allow_skip && g_player.Next()) {
        const gttradio::Track* track = g_player.Current();
        if (track != nullptr) {
          aml->ShowToast(false, "GTT Radio: %s", track->name.c_str());
        }
      }
      break;
    case 1:
      if (g_config.allow_prev && g_player.Previous()) {
        const gttradio::Track* track = g_player.Current();
        if (track != nullptr) {
          aml->ShowToast(false, "GTT Radio: %s", track->name.c_str());
        }
      }
      break;
    case 2:
      g_player.Stop();
      g_playback_started = false;
      aml->ShowToast(false, "GTT Radio: stopped");
      break;
    default:
      break;
  }
}

void ShowControlsDialog() {
  static const char* kItems[] = {"Next track", "Previous track", "Stop",
                                 "Close"};
  aml->ShowChoiceDialog("GTT Radio", kItems, 4, &OnControlsChoice, nullptr);
}

void OnLifecycle(int event, void* data) {
  (void)data;
  if (!g_config.enabled) {
    return;
  }
  if (event == LIFECYCLE_PAUSE || event == LIFECYCLE_FOCUS_LOST) {
    g_player.Pause();
    return;
  }
  if (event != LIFECYCLE_RESUME && event != LIFECYCLE_FOCUS_GAINED) {
    return;
  }
  /* Auto-rescan when the player comes back from the background. */
  if (!RescanRadio(false)) {
    return;
  }
  if (gtasa::Installed()) {
    g_player.Resume();
  } else if (g_config.autostart && !g_playback_started) {
    StartPlayback();
  }
}

void LoadConfiguration() {
  g_config_path = ResolveConfigPath();
  g_manifest_path = gttradio::JoinPath(
      gttradio::DirName(g_config_path), "gtt_radio.manifest");
  logger->Info("config: %s", g_config_path.c_str());

  std::vector<std::string> warnings;
  std::string error;
  if (!gttradio::EnsureConfigFile(g_config_path, &g_config, &warnings, &error)) {
    logger->Error("cannot read gtt_radio.ini: %s", error.c_str());
  }
  LogWarnings(warnings);
  logger->Info("playback mode: %s",
               gttradio::PlaybackModeName(g_config.playback_mode));
}

}  // namespace

ON_MOD_PRELOAD() { logger->SetTag("GTT Radio"); }

ON_MOD_LOAD() {
  logger->SetTag("GTT Radio");
  logger->Info("GTTDroid Custom Radio %s", modinfo->VersionString());

  g_amlaudio.Init(aml, logger);
  LoadConfiguration();
  /* [playback] backend= selects the sinks; auto wires both. */
  g_output.SetOpensl(g_config.audio_backend == "amlaudio" ? nullptr : &g_opensl);
  g_output.SetAmlAudio(g_config.audio_backend == "opensl" ? nullptr : &g_amlaudio);
  logger->Info("audio backend: %s (OpenSL ES %s, AMLAudio %s)",
               g_config.audio_backend.c_str(),
               g_opensl.Available() ? "ready" : "unavailable",
               g_amlaudio.Available() ? "ready" : "unavailable");

  if (!g_config.enabled) {
    logger->Info("disabled in gtt_radio.ini ([station] enabled=0)");
    return;
  }
  if (!RescanRadio(true)) {
    return;
  }

  gtasa::HookResult hooks = gtasa::HookResult::kDisabled;
  if (g_config.hooks_enabled) {
    const gtasa::RadioCallbacks callbacks = {&OnHookRadioStart,
                                             &OnHookRadioStop,
                                             &OnHookPause,
                                             &OnHookResume,
                                             &OnHookGameVolume};
    hooks = gtasa::Install(aml, logger, callbacks);
  }
  logger->Info("game hooks: %s", gtasa::ResultName(hooks));

  /*
   * With live hooks the station starts when the player enters a vehicle, so
   * autostart would double-play. Standalone mode keeps the old behaviour.
   */
  if (g_config.autostart && hooks != gtasa::HookResult::kInstalled) {
    StartPlayback();
  }
  if (g_config.show_controls) {
    ShowControlsDialog();
  }
  aml->AddLifecycleListener(&OnLifecycle, nullptr);
}

ON_ALL_MODS_LOAD() {
  /* An audio provider mod may have registered "AMLAudio" after our load. */
  if (!g_output.Available()) {
    g_amlaudio.Init(aml, logger);
    if (g_output.Available() && g_config.autostart && g_config.enabled &&
        !g_playback_started && !gtasa::Installed()) {
      StartPlayback();
    }
  }
}

ON_NEW_INTERFACE() {
  if (name != nullptr && std::strcmp(name, "AMLAudio") == 0 &&
      !g_output.Available()) {
    g_amlaudio.Init(aml, logger);
    if (g_config.audio_backend != "opensl") {
      g_output.SetAmlAudio(&g_amlaudio);
    }
    if (g_config.autostart && g_config.enabled && !g_playback_started &&
        !gtasa::Installed()) {
      StartPlayback();
    }
  }
}

ON_MOD_UNLOAD() {
  aml->RemoveLifecycleListener(&OnLifecycle, nullptr);
  g_player.Stop();
  g_playback_started = false;
}
