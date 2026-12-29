/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_OPENSL_OUTPUT_H
#define GTTRADIO_OPENSL_OUTPUT_H

#include <memory>

#include "gttradio/player.h"

namespace gttradio {

/*
 * Self-contained audio sink: minimp3 (CC0, aml/third_party/minimp3) decodes
 * MP3 straight into an OpenSL ES buffer queue. No FFmpeg, no Java, no
 * third-party .so, and RAM stays at ~50 KB (four frame buffers + decoder).
 *
 * WAV is not decoded here: the OpenSL path exists for MP3 folders, the
 * AMLAudio backend keeps handling everything else when it is present.
 */
class OpenslAudioOutput : public IAudioOutput {
 public:
  OpenslAudioOutput();
  ~OpenslAudioOutput() override;

  OpenslAudioOutput(const OpenslAudioOutput&) = delete;
  OpenslAudioOutput& operator=(const OpenslAudioOutput&) = delete;

  const char* Name() const override;
  bool Available() const override;
  bool Play(const std::string& path, float volume,
            std::function<void()> on_finished) override;
  void Stop() override;
  void Pause() override;
  void Resume() override;
  void SetVolume(float volume) override;
  bool IsPlaying() const override;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace gttradio

#endif /* GTTRADIO_OPENSL_OUTPUT_H */
