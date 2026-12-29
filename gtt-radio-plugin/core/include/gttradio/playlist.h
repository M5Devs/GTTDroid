/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_PLAYLIST_H
#define GTTRADIO_PLAYLIST_H

#include <cstdint>
#include <string_view>
#include <vector>

#include "gttradio/playback.h"
#include "gttradio/scanner.h"

namespace gttradio {

/*
 * Ordered play queue with an explicit history so "previous" works even in
 * shuffle mode. Shuffle uses a seeded Fisher-Yates pass; every new cycle
 * starts with a different track than the one that just finished, so a track
 * never repeats back to back (unless it is the only one).
 */
class Playlist {
 public:
  Playlist() = default;

  void SetTracks(std::vector<Track> tracks);
  void SetMode(PlaybackMode mode, std::uint32_t seed = 0);
  void SetShuffle(bool enabled, std::uint32_t seed = 0);

  /* Rebuilds the order from scratch; the first track becomes current. */
  void Reset();

  std::size_t Count() const { return tracks_.size(); }
  bool Empty() const { return tracks_.empty(); }

  const Track* Current() const;
  const Track* Next();
  const Track* Previous();

  /* 0-based position inside the current play order. */
  std::size_t Position() const { return position_; }
  std::size_t Cycle() const { return cycle_; }
  std::uint32_t Seed() const { return seed_; }
  PlaybackMode Mode() const { return mode_; }
  bool Shuffled() const { return mode_ == PlaybackMode::kRandom; }
  const std::vector<std::size_t>& Order() const { return order_; }
  const std::vector<Track>& Tracks() const { return tracks_; }

 private:
  void BuildOrder(std::size_t avoid_first_index, bool has_avoid);
  static std::uint32_t Mix(std::uint32_t seed, std::uint32_t salt);

  std::vector<Track> tracks_;
  std::vector<std::size_t> order_;
  std::vector<std::size_t> history_; /* track indices, oldest first */
  std::size_t position_ = 0;
  std::size_t cycle_ = 0;
  PlaybackMode mode_ = PlaybackMode::kRandom;
  std::uint32_t seed_ = 1;
  bool started_ = false;
};

}  // namespace gttradio

#endif /* GTTRADIO_PLAYLIST_H */
