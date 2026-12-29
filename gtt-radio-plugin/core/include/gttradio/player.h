/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_PLAYER_H
#define GTTRADIO_PLAYER_H

#include <atomic>
#include <functional>
#include <mutex>
#include <string>

#include "gttradio/playlist.h"

namespace gttradio {

/*
 * Audio sink abstraction. The AML adapter implements it on top of the
 * documented "AMLAudio" interface; tests use a fake. Implementations must
 * never throw and must fail cleanly when the backend is unavailable.
 */
class IAudioOutput {
 public:
  virtual ~IAudioOutput() = default;
  virtual const char* Name() const = 0;
  virtual bool Available() const = 0;
  /* Starts path; `on_finished` runs once when playback ends or fails. */
  virtual bool Play(const std::string& path, float volume,
                    std::function<void()> on_finished) = 0;
  virtual void Stop() = 0;
  virtual void Pause() = 0;
  virtual void Resume() = 0;
  virtual void SetVolume(float volume) = 0;
  virtual bool IsPlaying() const = 0;
};

/*
 * Drives the playlist against an output. All methods are safe to call from
 * different threads (AML audio callbacks call OnTrackFinished()).
 */
class Player {
 public:
  Player() = default;
  Player(const Player&) = delete;
  Player& operator=(const Player&) = delete;

  void SetPlaylist(Playlist* playlist);
  void SetOutput(IAudioOutput* output);
  void SetOnTrackChanged(std::function<void(const Track*)> callback);

  bool Start();
  bool Next();
  bool Previous();
  void Stop();
  void Pause();
  void Resume();
  void TogglePause();
  bool IsPlaying() const;
  void SetVolume(float volume); /* 0.0 .. 1.0 */
  float Volume() const;

  const Track* Current() const;
  const std::string& LastError() const;

  /* Output callback: advances to the next track when auto-advance is on. */
  void OnTrackFinished();

 private:
  bool PlayCurrentLocked();
  void SetErrorLocked(const std::string& error);

  mutable std::recursive_mutex mutex_;
  Playlist* playlist_ = nullptr;
  IAudioOutput* output_ = nullptr;
  std::function<void(const Track*)> on_track_changed_;
  bool playing_ = false;
  bool paused_ = false;
  float volume_ = 0.8f;
  std::string last_error_;
  std::atomic<std::uint64_t> play_generation_{0};
};

}  // namespace gttradio

#endif /* GTTRADIO_PLAYER_H */
