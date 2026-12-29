/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_BACKEND_ROUTER_H
#define GTTRADIO_BACKEND_ROUTER_H

#include <string>

#include "gttradio/player.h"

namespace gttradio {

/*
 * Picks the sink per track: MP3 goes to the built-in OpenSL ES + minimp3
 * output (no external mod needed), everything else uses the AML "AMLAudio"
 * provider when one is installed. Both can be absent; the router then simply
 * reports unavailable and the plugin stays silent instead of crashing.
 */
class BackendRouter : public IAudioOutput {
 public:
  void SetOpensl(IAudioOutput* output) { opensl_ = output; }
  void SetAmlAudio(IAudioOutput* output) { amlaudio_ = output; }

  const char* Name() const override { return "router"; }

  bool Available() const override {
    return (opensl_ != nullptr && opensl_->Available()) ||
           (amlaudio_ != nullptr && amlaudio_->Available());
  }

  bool Play(const std::string& path, float volume,
            std::function<void()> on_finished) override {
    active_ = Choose(path);
    if (active_ == nullptr) {
      return false;
    }
    return active_->Play(path, volume, on_finished);
  }

  void Stop() override {
    if (active_ != nullptr) {
      active_->Stop();
    }
  }

  void Pause() override {
    if (active_ != nullptr) {
      active_->Pause();
    }
  }

  void Resume() override {
    if (active_ != nullptr) {
      active_->Resume();
    }
  }

  void SetVolume(float volume) override {
    if (opensl_ != nullptr) {
      opensl_->SetVolume(volume);
    }
    if (amlaudio_ != nullptr) {
      amlaudio_->SetVolume(volume);
    }
  }

  bool IsPlaying() const override {
    return active_ != nullptr && active_->IsPlaying();
  }

 private:
  IAudioOutput* Choose(const std::string& path) const {
    const bool is_mp3 = path.size() > 4 &&
                        path.compare(path.size() - 4, 4, ".mp3") == 0;
    if (is_mp3 && opensl_ != nullptr && opensl_->Available()) {
      return opensl_;
    }
    if (amlaudio_ != nullptr && amlaudio_->Available()) {
      return amlaudio_;
    }
    if (is_mp3 && opensl_ != nullptr && opensl_->Available()) {
      return opensl_;
    }
    return nullptr;
  }

  IAudioOutput* opensl_ = nullptr;
  IAudioOutput* amlaudio_ = nullptr;
  IAudioOutput* active_ = nullptr;
};

}  // namespace gttradio

#endif /* GTTRADIO_BACKEND_ROUTER_H */
