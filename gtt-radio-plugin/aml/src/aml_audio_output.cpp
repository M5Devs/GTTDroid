/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "aml_audio_output.h"

#include <mod/amlmod.h>
#include <mod/logger.h>

void AmlAudioOutput::Init(void* aml_pointer, Logger* logger) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  logger_ = logger;
  (void)aml_pointer; /* the interface is resolved through GetInterface() */
  audio_ = static_cast<IAudio*>(GetInterface("AMLAudio"));
  if (logger_ != nullptr) {
    if (audio_ != nullptr) {
      logger_->Info("AMLAudio interface found (streaming playback)");
    } else {
      logger_->Print(LogP_Warn,
                     "AMLAudio interface not found; playback disabled until "
                     "an audio provider mod registers it");
    }
  }
}

bool AmlAudioOutput::Available() const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return audio_ != nullptr;
}

bool AmlAudioOutput::Play(const std::string& path, float volume,
                          std::function<void()> on_finished) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (audio_ == nullptr) {
    return false;
  }
  StopLocked();
  volume_ = volume;
  on_finished_ = std::move(on_finished);

  sound_ = audio_->LoadStreamFromFile(path.c_str(), &AmlAudioOutput::OnLoaded,
                                      this);
  if (sound_ == nullptr) {
    sound_ = audio_->LoadFromFile(path.c_str(), &AmlAudioOutput::OnLoaded, this);
  }
  if (sound_ == nullptr) {
    if (logger_ != nullptr) {
      logger_->Error("cannot load '%s'", path.c_str());
    }
    on_finished_ = nullptr;
    return false;
  }
  audio_->SetVoiceEndCallback(sound_, &AmlAudioOutput::OnVoiceEnd, this);
  voice_ = audio_->Play(sound_, volume_, false);
  if (voice_ == nullptr) {
    audio_->Unload(sound_);
    sound_ = nullptr;
    on_finished_ = nullptr;
    return false;
  }
  return true;
}

void AmlAudioOutput::StopLocked() {
  if (audio_ == nullptr) {
    return;
  }
  if (voice_ != nullptr) {
    audio_->Stop(voice_);
    voice_ = nullptr;
  }
  if (sound_ != nullptr) {
    audio_->Unload(sound_);
    sound_ = nullptr;
  }
  on_finished_ = nullptr;
}

void AmlAudioOutput::Stop() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  StopLocked();
}

void AmlAudioOutput::Pause() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (audio_ != nullptr && voice_ != nullptr) {
    audio_->Pause(voice_);
  }
}

void AmlAudioOutput::Resume() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (audio_ != nullptr && voice_ != nullptr) {
    audio_->Resume(voice_);
  }
}

void AmlAudioOutput::SetVolume(float volume) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  volume_ = volume;
  if (audio_ != nullptr && voice_ != nullptr) {
    audio_->SetVolume(voice_, volume);
  }
}

bool AmlAudioOutput::IsPlaying() const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return audio_ != nullptr && voice_ != nullptr && audio_->IsPlaying(voice_);
}

void AmlAudioOutput::OnLoaded(AudioSoundHandle sound, bool success,
                              void* user) {
  AmlAudioOutput* self = static_cast<AmlAudioOutput*>(user);
  if (self == nullptr) {
    return;
  }
  std::lock_guard<std::recursive_mutex> lock(self->mutex_);
  if (!success && sound == self->sound_) {
    if (self->logger_ != nullptr) {
      self->logger_->Error("audio provider failed to decode a track");
    }
    std::function<void()> callback = std::move(self->on_finished_);
    self->on_finished_ = nullptr;
    if (callback) {
      callback();
    }
  }
}

void AmlAudioOutput::OnVoiceEnd(AudioVoiceHandle voice, eAudioEndReason reason,
                                void* user) {
  AmlAudioOutput* self = static_cast<AmlAudioOutput*>(user);
  if (self == nullptr) {
    return;
  }
  std::function<void()> callback;
  {
    std::lock_guard<std::recursive_mutex> lock(self->mutex_);
    if (voice != self->voice_) {
      return;
    }
    self->voice_ = nullptr;
    if (reason != AUDIO_END_FINISHED) {
      return;
    }
    callback = std::move(self->on_finished_);
    self->on_finished_ = nullptr;
  }
  /* Called without the backend lock: the player will start the next track. */
  if (callback) {
    callback();
  }
}
