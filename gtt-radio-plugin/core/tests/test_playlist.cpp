/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/playlist.h"

#include <string>
#include <vector>

#include "test_util.h"

using namespace gttradio;

namespace {

std::vector<Track> MakeTracks(int count) {
  std::vector<Track> tracks;
  for (int i = 0; i < count; ++i) {
    Track track;
    track.path = "/music/" + std::to_string(i) + ".mp3";
    track.name = std::to_string(i) + ".mp3";
    track.size = 1000;
    tracks.push_back(track);
  }
  return tracks;
}

}  // namespace

void AddPlaylistTests(gtttest::Suite* suite) {
  suite->Add("playlist/sequential next and previous", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(3));
    playlist.SetShuffle(false, 1);
    CHECK_EQ(playlist.Current()->name, std::string("0.mp3"));
    CHECK_EQ(playlist.Next()->name, std::string("1.mp3"));
    CHECK_EQ(playlist.Next()->name, std::string("2.mp3"));
    CHECK_EQ(playlist.Next()->name, std::string("0.mp3")); /* wraps */
    CHECK_EQ(playlist.Previous()->name, std::string("2.mp3"));
    CHECK_EQ(playlist.Previous()->name, std::string("1.mp3"));
  });

  suite->Add("playlist/empty and single track", []() {
    Playlist empty;
    empty.SetTracks({});
    CHECK(empty.Empty());
    CHECK(empty.Current() == nullptr);
    CHECK(empty.Next() == nullptr);
    CHECK(empty.Previous() == nullptr);

    Playlist single;
    single.SetTracks(MakeTracks(1));
    CHECK_EQ(single.Current()->name, std::string("0.mp3"));
    CHECK_EQ(single.Next()->name, std::string("0.mp3"));
    CHECK_EQ(single.Previous()->name, std::string("0.mp3"));
  });

  suite->Add("playlist/shuffle is deterministic per seed", []() {
    Playlist a;
    a.SetTracks(MakeTracks(8));
    a.SetShuffle(true, 1234);
    Playlist b;
    b.SetTracks(MakeTracks(8));
    b.SetShuffle(true, 1234);
    CHECK(a.Order() == b.Order());
    for (std::size_t i = 0; i < a.Order().size(); ++i) {
      CHECK_EQ(a.Order()[i], b.Order()[i]);
    }
    Playlist c;
    c.SetTracks(MakeTracks(8));
    c.SetShuffle(true, 99);
    CHECK(!(a.Order() == c.Order()));
  });

  suite->Add("playlist/shuffle never repeats back to back", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(3));
    playlist.SetShuffle(true, 7);
    std::string previous = playlist.Current()->name;
    for (int i = 0; i < 60; ++i) {
      const Track* next = playlist.Next();
      CHECK(next != nullptr);
      CHECK(next->name != previous);
      previous = next->name;
    }
    CHECK(playlist.Cycle() >= 10u);
  });

  suite->Add("playlist/shuffle covers every track each cycle", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(5));
    playlist.SetShuffle(true, 3);
    std::vector<int> seen(5, 0);
    seen[std::stoi(playlist.Current()->name)]++;
    for (int i = 0; i < 4; ++i) {
      seen[std::stoi(playlist.Next()->name)]++;
    }
    for (int count : seen) {
      CHECK_EQ(count, 1);
    }
  });

  suite->Add("playlist/previous walks the shuffle history", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(4));
    playlist.SetShuffle(true, 11);
    const std::string first = playlist.Current()->name;
    const std::string second = playlist.Next()->name;
    const std::string third = playlist.Next()->name;
    CHECK_EQ(playlist.Previous()->name, second);
    CHECK_EQ(playlist.Previous()->name, first);
    CHECK_EQ(playlist.Next()->name, second);
    CHECK_EQ(playlist.Next()->name, third);
  });

  suite->Add("playlist/sequential mode keeps file order", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(3));
    playlist.SetMode(PlaybackMode::kSequential, 42);
    CHECK(playlist.Mode() == PlaybackMode::kSequential);
    CHECK(!playlist.Shuffled());
    CHECK_EQ(playlist.Current()->name, std::string("0.mp3"));
    CHECK_EQ(playlist.Next()->name, std::string("1.mp3"));
    CHECK_EQ(playlist.Next()->name, std::string("2.mp3"));
    CHECK_EQ(playlist.Next()->name, std::string("0.mp3"));
  });

  suite->Add("playlist/radio mode tunes in mid-playlist deterministically", []() {
    Playlist a;
    a.SetTracks(MakeTracks(10));
    a.SetMode(PlaybackMode::kRadio, 7);
    Playlist b;
    b.SetTracks(MakeTracks(10));
    b.SetMode(PlaybackMode::kRadio, 7);
    CHECK(a.Mode() == PlaybackMode::kRadio);
    CHECK_EQ(a.Current()->name, b.Current()->name);
    CHECK(a.Position() > 0u); /* joined somewhere inside the list */

    /* It then continues in file order and loops. */
    const std::string first = a.Current()->name;
    for (int i = 0; i < 10; ++i) {
      a.Next();
    }
    CHECK_EQ(a.Current()->name, first);
  });

  suite->Add("playlist/mode names roundtrip", []() {
    PlaybackMode mode = PlaybackMode::kRandom;
    CHECK(PlaybackModeFromString("RADIO", &mode));
    CHECK(mode == PlaybackMode::kRadio);
    CHECK(PlaybackModeFromString(" sequential ", &mode));
    CHECK(mode == PlaybackMode::kSequential);
    CHECK(PlaybackModeFromString("shuffle", &mode));
    CHECK(mode == PlaybackMode::kRandom);
    CHECK(!PlaybackModeFromString("warp", &mode));
    CHECK_EQ(std::string(PlaybackModeName(PlaybackMode::kRadio)), std::string("radio"));
  });

  suite->Add("playlist/reset returns to the first track", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(4));
    playlist.SetShuffle(true, 5);
    const std::string first = playlist.Current()->name;
    playlist.Next();
    playlist.Next();
    playlist.Reset();
    CHECK_EQ(playlist.Current()->name, first);
    CHECK_EQ(playlist.Position(), 0u);
  });
}
