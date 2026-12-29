/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/player.h"

#include <string>
#include <vector>

#include "test_util.h"

using namespace gttradio;

namespace {

class FakeOutput : public IAudioOutput {
 public:
  const char* Name() const override { return "fake"; }
  bool Available() const override { return available; }
  bool Play(const std::string& path, float volume,
            std::function<void()> on_finished) override {
    if (!available) {
      return false;
    }
    played.push_back(path);
    last_volume = volume;
    on_finished_ = std::move(on_finished);
    playing = true;
    return true;
  }
  void Stop() override {
    playing = false;
    on_finished_ = nullptr;
  }
  void Pause() override { playing = false; }
  void Resume() override { playing = true; }
  void SetVolume(float volume) override { last_volume = volume; }
  bool IsPlaying() const override { return playing; }

  void Finish() {
    auto callback = on_finished_;
    on_finished_ = nullptr;
    playing = false;
    if (callback) {
      callback();
    }
  }

  bool available = true;
  bool playing = false;
  float last_volume = 0.0f;
  std::vector<std::string> played;
  std::function<void()> on_finished_;
};

std::vector<Track> MakeTracks(int count) {
  std::vector<Track> tracks;
  for (int i = 0; i < count; ++i) {
    Track track;
    track.path = "/music/" + std::to_string(i) + ".mp3";
    track.name = std::to_string(i) + ".mp3";
    tracks.push_back(track);
  }
  return tracks;
}

}  // namespace

void AddPlayerTests(gtttest::Suite* suite) {
  suite->Add("player/start next previous stop", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(3));
    playlist.SetShuffle(false, 1);
    FakeOutput output;
    Player player;
    player.SetPlaylist(&playlist);
    player.SetOutput(&output);
    player.SetVolume(0.5f);

    CHECK(player.Start());
    CHECK_EQ(output.played.size(), 1u);
    CHECK_EQ(output.played.back(), std::string("/music/0.mp3"));
    CHECK_NEAR(output.last_volume, 0.5, 1e-6);
    CHECK(player.IsPlaying());

    CHECK(player.Next());
    CHECK_EQ(output.played.back(), std::string("/music/1.mp3"));
    CHECK(player.Previous());
    CHECK_EQ(output.played.back(), std::string("/music/0.mp3"));
    player.Stop();
    CHECK(!player.IsPlaying());
  });

  suite->Add("player/auto advances when a track finishes", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(3));
    playlist.SetShuffle(false, 1);
    FakeOutput output;
    Player player;
    player.SetPlaylist(&playlist);
    player.SetOutput(&output);
    CHECK(player.Start());
    output.Finish();
    CHECK_EQ(output.played.size(), 2u);
    CHECK_EQ(output.played.back(), std::string("/music/1.mp3"));
    CHECK(player.IsPlaying());
  });

  suite->Add("player/no backend fails cleanly", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(2));
    Player player;
    player.SetPlaylist(&playlist);
    CHECK(!player.Start());
    CHECK(player.LastError().find("backend") != std::string::npos);
    CHECK(!player.IsPlaying());
  });

  suite->Add("player/unavailable backend fails cleanly", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(2));
    FakeOutput output;
    output.available = false;
    Player player;
    player.SetPlaylist(&playlist);
    player.SetOutput(&output);
    CHECK(!player.Start());
    CHECK(output.played.empty());
  });

  suite->Add("player/empty playlist fails cleanly", []() {
    Playlist playlist;
    FakeOutput output;
    Player player;
    player.SetPlaylist(&playlist);
    player.SetOutput(&output);
    CHECK(!player.Start());
    CHECK(!player.LastError().empty());
  });

  suite->Add("player/pause and resume", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(2));
    FakeOutput output;
    Player player;
    player.SetPlaylist(&playlist);
    player.SetOutput(&output);
    CHECK(player.Start());
    player.Pause();
    CHECK(!player.IsPlaying());
    player.Resume();
    CHECK(player.IsPlaying());
    player.TogglePause();
    CHECK(!player.IsPlaying());
    player.TogglePause();
    CHECK(player.IsPlaying());
  });

  suite->Add("player/volume is clamped", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(1));
    FakeOutput output;
    Player player;
    player.SetPlaylist(&playlist);
    player.SetOutput(&output);
    player.SetVolume(5.0f);
    CHECK_NEAR(player.Volume(), 1.0, 1e-6);
    player.SetVolume(-2.0f);
    CHECK_NEAR(player.Volume(), 0.0, 1e-6);
  });

  suite->Add("player/track change callback", []() {
    Playlist playlist;
    playlist.SetTracks(MakeTracks(2));
    playlist.SetShuffle(false, 1);
    FakeOutput output;
    Player player;
    player.SetPlaylist(&playlist);
    player.SetOutput(&output);
    std::vector<std::string> changes;
    player.SetOnTrackChanged(
        [&changes](const Track* track) { changes.push_back(track->name); });
    CHECK(player.Start());
    CHECK(player.Next());
    CHECK_EQ(changes.size(), 2u);
    CHECK_EQ(changes[0], std::string("0.mp3"));
    CHECK_EQ(changes[1], std::string("1.mp3"));
  });
}
