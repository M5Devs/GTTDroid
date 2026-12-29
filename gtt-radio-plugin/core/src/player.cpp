/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/player.h"

#include <algorithm>
#include <atomic>
#include <memory>

namespace gttradio {

void Player::SetPlaylist(Playlist* playlist) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  playlist_ = playlist;
}

void Player::SetOutput(IAudioOutput* output) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  output_ = output;
}

void Player::SetOnTrackChanged(std::function<void(const Track*)> callback) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  on_track_changed_ = std::move(callback);
}

void Player::SetErrorLocked(const std::string& error) {
  last_error_ = error;
}

bool Player::PlayCurrentLocked() {
  if (playlist_ == nullptr) {
    SetErrorLocked("no playlist");
    return false;
  }
  const Track* track = playlist_->Current();
  if (track == nullptr) {
    SetErrorLocked("playlist is empty");
    return false;
  }
  if (output_ == nullptr || !output_->Available()) {
    SetErrorLocked("no audio backend available");
    return false;
  }

  const std::uint64_t generation = ++play_generation_;
  const bool ok = output_->Play(
      track->path, volume_, [this, generation]() {
        if (generation != play_generation_.load()) {
          return;
        }
        OnTrackFinished();
      });
  if (!ok) {
    SetErrorLocked(std::string("backend failed to play '") + track->path + "'");
    playing_ = false;
    return false;
  }
  last_error_.clear();
  if (on_track_changed_) {
    on_track_changed_(track);
  }
  return true;
}

bool Player::Start() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (playlist_ == nullptr || playlist_->Empty()) {
    SetErrorLocked("playlist is empty");
    return false;
  }
  playing_ = true;
  paused_ = false;
  if (!PlayCurrentLocked()) {
    playing_ = false;
    return false;
  }
  return true;
}

bool Player::Next() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (playlist_ == nullptr || playlist_->Empty()) {
    SetErrorLocked("playlist is empty");
    return false;
  }
  if (playlist_->Next() == nullptr) {
    SetErrorLocked("no next track");
    return false;
  }
  playing_ = true;
  paused_ = false;
  if (!PlayCurrentLocked()) {
    playing_ = false;
    return false;
  }
  return true;
}

bool Player::Previous() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (playlist_ == nullptr || playlist_->Empty()) {
    SetErrorLocked("playlist is empty");
    return false;
  }
  if (playlist_->Previous() == nullptr) {
    SetErrorLocked("no previous track");
    return false;
  }
  playing_ = true;
  paused_ = false;
  if (!PlayCurrentLocked()) {
    playing_ = false;
    return false;
  }
  return true;
}

void Player::Stop() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  ++play_generation_;
  if (output_ != nullptr) {
    output_->Stop();
  }
  playing_ = false;
  paused_ = false;
}

void Player::Pause() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (playing_ && output_ != nullptr) {
    output_->Pause();
    paused_ = true;
  }
}

void Player::Resume() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (playing_ && output_ != nullptr) {
    output_->Resume();
    paused_ = false;
  }
}

void Player::TogglePause() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (paused_) {
    Resume();
  } else {
    Pause();
  }
}

bool Player::IsPlaying() const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return playing_ && !paused_;
}

void Player::SetVolume(float volume) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  volume_ = std::min(1.0f, std::max(0.0f, volume));
  if (output_ != nullptr) {
    output_->SetVolume(volume_);
  }
}

float Player::Volume() const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return volume_;
}

const Track* Player::Current() const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return playlist_ != nullptr ? playlist_->Current() : nullptr;
}

const std::string& Player::LastError() const { return last_error_; }

void Player::OnTrackFinished() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (!playing_) {
    return;
  }
  if (playlist_ == nullptr || playlist_->Empty()) {
    playing_ = false;
    return;
  }
  if (playlist_->Next() == nullptr) {
    playing_ = false;
    return;
  }
  if (!PlayCurrentLocked()) {
    playing_ = false;
  }
}

}  // namespace gttradio
