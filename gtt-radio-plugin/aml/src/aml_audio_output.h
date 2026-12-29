/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_AML_AUDIO_OUTPUT_H
#define GTTRADIO_AML_AUDIO_OUTPUT_H

#include <functional>
#include <mutex>
#include <string>

#include <mod/iaudio.h>

#include "gttradio/player.h"

class Logger;

/*
 * gttradio::IAudioOutput on top of AML's documented "AMLAudio" interface.
 * Uses LoadStreamFromFile() so tracks are decoded while playing instead of
 * being loaded into RAM, and fails cleanly when the interface is missing.
 */
class AmlAudioOutput final : public gttradio::IAudioOutput {
 public:
  void Init(void* aml, Logger* logger);

  const char* Name() const override { return "AMLAudio"; }
  bool Available() const override;
  bool Play(const std::string& path, float volume,
            std::function<void()> on_finished) override;
  void Stop() override;
  void Pause() override;
  void Resume() override;
  void SetVolume(float volume) override;
  bool IsPlaying() const override;

 private:
  void StopLocked();
  static void OnLoaded(AudioSoundHandle sound, bool success, void* user);
  static void OnVoiceEnd(AudioVoiceHandle voice, eAudioEndReason reason,
                         void* user);

  mutable std::recursive_mutex mutex_;
  IAudio* audio_ = nullptr;
  Logger* logger_ = nullptr;
  AudioSoundHandle sound_ = nullptr;
  AudioVoiceHandle voice_ = nullptr;
  std::function<void()> on_finished_;
  float volume_ = 1.0f;
};

#endif /* GTTRADIO_AML_AUDIO_OUTPUT_H */
