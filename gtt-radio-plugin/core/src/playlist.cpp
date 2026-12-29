/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/playlist.h"

#include <numeric>

namespace gttradio {
namespace {

std::string TrimAscii(std::string_view text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && (text[begin] == ' ' || text[begin] == '\t')) {
    ++begin;
  }
  while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t')) {
    --end;
  }
  return std::string(text.substr(begin, end - begin));
}

std::uint64_t NextRandom(std::uint64_t* state) {
  std::uint64_t x = *state;
  x ^= x << 13;
  x ^= x >> 7;
  x ^= x << 17;
  *state = x;
  return x;
}

}  // namespace

std::uint32_t Playlist::Mix(std::uint32_t seed, std::uint32_t salt) {
  std::uint64_t z = static_cast<std::uint64_t>(seed) * 0x9E3779B97F4A7C15ull +
                    static_cast<std::uint64_t>(salt) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  z ^= z >> 31;
  return static_cast<std::uint32_t>(z & 0xFFFFFFFFu);
}

const char* PlaybackModeName(PlaybackMode mode) {
  switch (mode) {
    case PlaybackMode::kSequential:
      return "sequential";
    case PlaybackMode::kRadio:
      return "radio";
    case PlaybackMode::kRandom:
    default:
      return "random";
  }
}

bool PlaybackModeFromString(std::string_view text, PlaybackMode* out) {
  std::string value = TrimAscii(text);
  for (char& c : value) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  PlaybackMode parsed;
  if (value == "random" || value == "shuffle") {
    parsed = PlaybackMode::kRandom;
  } else if (value == "sequential" || value == "sequence" || value == "ordered") {
    parsed = PlaybackMode::kSequential;
  } else if (value == "radio" || value == "station") {
    parsed = PlaybackMode::kRadio;
  } else {
    return false;
  }
  if (out != nullptr) {
    *out = parsed;
  }
  return true;
}

void Playlist::SetTracks(std::vector<Track> tracks) {
  tracks_ = std::move(tracks);
  Reset();
}

void Playlist::SetMode(PlaybackMode mode, std::uint32_t seed) {
  mode_ = mode;
  seed_ = seed == 0 ? 1u : seed;
  Reset();
}

void Playlist::SetShuffle(bool enabled, std::uint32_t seed) {
  SetMode(enabled ? PlaybackMode::kRandom : PlaybackMode::kSequential, seed);
}

void Playlist::Reset() {
  history_.clear();
  position_ = 0;
  cycle_ = 0;
  started_ = false;
  order_.resize(tracks_.size());
  std::iota(order_.begin(), order_.end(), std::size_t{0});
  BuildOrder(0, false);
  if (mode_ == PlaybackMode::kRadio && order_.size() > 1) {
    /* Tune in mid-broadcast instead of always starting at track one. */
    position_ = Mix(seed_, 0x5EEDu) % order_.size();
  }
}

void Playlist::BuildOrder(std::size_t avoid_first_index, bool has_avoid) {
  order_.resize(tracks_.size());
  std::iota(order_.begin(), order_.end(), std::size_t{0});
  if (mode_ != PlaybackMode::kRandom || order_.size() < 2) {
    return;
  }

  std::uint64_t state = Mix(seed_, static_cast<std::uint32_t>(cycle_ + 1));
  state |= 1u; /* xorshift must never start at zero */
  for (std::size_t i = order_.size() - 1; i > 0; --i) {
    std::size_t j = static_cast<std::size_t>(NextRandom(&state) % (i + 1));
    std::swap(order_[i], order_[j]);
  }

  if (has_avoid && order_[0] == avoid_first_index) {
    for (std::size_t i = 1; i < order_.size(); ++i) {
      if (order_[i] != avoid_first_index) {
        std::swap(order_[0], order_[i]);
        break;
      }
    }
  }
}

const Track* Playlist::Current() const {
  if (tracks_.empty() || order_.empty()) {
    return nullptr;
  }
  return &tracks_[order_[position_]];
}

const Track* Playlist::Next() {
  if (tracks_.empty()) {
    return nullptr;
  }
  const std::size_t current = order_[position_];
  history_.push_back(current);
  if (history_.size() > 1024) {
    history_.erase(history_.begin());
  }

  if (position_ + 1 < order_.size()) {
    ++position_;
    started_ = true;
    return Current();
  }

  ++cycle_;
  BuildOrder(current, mode_ == PlaybackMode::kRandom);
  position_ = 0;
  started_ = true;
  return Current();
}

const Track* Playlist::Previous() {
  if (tracks_.empty()) {
    return nullptr;
  }
  if (!history_.empty() && history_.back() == order_[position_]) {
    history_.pop_back();
  }
  if (history_.empty()) {
    position_ = order_.size() - 1;
    return Current();
  }

  const std::size_t previous = history_.back();
  for (std::size_t i = 0; i < order_.size(); ++i) {
    if (order_[i] == previous) {
      position_ = i;
      return Current();
    }
  }
  position_ = (position_ + order_.size() - 1) % order_.size();
  return Current();
}

}  // namespace gttradio
