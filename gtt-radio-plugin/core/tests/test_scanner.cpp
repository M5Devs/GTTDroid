/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/scanner.h"

#include <string>

#include "test_util.h"

using namespace gttradio;

namespace {

void MakeTree(const std::filesystem::path& root) {
  gtttest::WriteFile(root / "b_track.mp3", std::string(800, 'b'));
  gtttest::WriteFile(root / "a_track.MP3", std::string(800, 'a'));
  gtttest::WriteFile(root / "sound_01.wav", std::string(800, 'w'));
  gtttest::WriteFile(root / "notes.txt", "not audio");
  gtttest::WriteFile(root / ".hidden.mp3", std::string(800, 'h'));
  gtttest::WriteFile(root / "tiny.mp3", "x");
  gtttest::WriteFile(root / "sub" / "c_track.ogg", std::string(800, 'c'));
  gtttest::WriteFile(root / "sub" / ".hidden_dir" / "d.mp3",
                     std::string(800, 'd'));
}

}  // namespace

void AddScannerTests(gtttest::Suite* suite) {
  suite->Add("scanner/finds audio recursively and sorts", []() {
    gtttest::TempDir dir("scan-recursive");
    MakeTree(dir.path());
    ScanOptions options;
    options.min_bytes = 0;
    ScanResult result = ScanFolder(dir.path().string(), options);
    CHECK(result.ok);
    CHECK_EQ(result.tracks.size(), 5u);
    CHECK(result.tracks[0].path.find("a_track.MP3") != std::string::npos);
    CHECK(result.tracks[1].path.find("b_track.mp3") != std::string::npos);
    CHECK(result.tracks[2].path.find("sound_01.wav") != std::string::npos);
    CHECK(result.tracks[3].path.find("c_track.ogg") != std::string::npos);
    CHECK(result.tracks[4].path.find("tiny.mp3") != std::string::npos);
    CHECK_EQ(result.total_bytes, 3201u);
    CHECK(result.tracks[0].path < result.tracks[1].path);
  });

  suite->Add("scanner/flat mode ignores subdirectories", []() {
    gtttest::TempDir dir("scan-flat");
    MakeTree(dir.path());
    ScanOptions options;
    options.recursive = false;
    options.min_bytes = 0;
    ScanResult result = ScanFolder(dir.path().string(), options);
    CHECK_EQ(result.tracks.size(), 4u); /* includes the 1-byte file */
  });

  suite->Add("scanner/skips hidden empty and non-audio", []() {
    gtttest::TempDir dir("scan-filter");
    MakeTree(dir.path());
    ScanOptions options;
    options.min_bytes = 512;
    ScanResult result = ScanFolder(dir.path().string(), options);
    CHECK_EQ(result.tracks.size(), 4u);
    for (const Track& track : result.tracks) {
      CHECK(track.path.find(".hidden") == std::string::npos);
      CHECK(track.path.find("tiny.mp3") == std::string::npos);
      CHECK(track.path.find("notes.txt") == std::string::npos);
    }
    CHECK(!result.warnings.empty()); /* tiny.mp3 is reported */
  });

  suite->Add("scanner/extension toggles", []() {
    gtttest::TempDir dir("scan-ext");
    MakeTree(dir.path());
    ScanOptions options;
    options.min_bytes = 0;
    options.include_wav = false;
    options.include_ogg = false;
    ScanResult result = ScanFolder(dir.path().string(), options);
    CHECK_EQ(result.tracks.size(), 3u);
    CHECK_EQ(ExtensionLower("A/B/C.MP3"), std::string("mp3"));
    CHECK_EQ(ExtensionLower("noext"), std::string(""));
    CHECK_EQ(ExtensionLower("dir.mp3/file"), std::string(""));
  });

  suite->Add("scanner/hidden name helper", []() {
    CHECK(IsHiddenName(".nomedia"));
    CHECK(!IsHiddenName("song.mp3"));
    CHECK(!IsHiddenName("."));
    CHECK(!IsHiddenName(".."));
  });

  suite->Add("scanner/missing root fails cleanly", []() {
    ScanOptions options;
    ScanResult result = ScanFolder("/definitely/not/here", options);
    CHECK(!result.ok);
    CHECK(!result.error.empty());
    CHECK(result.tracks.empty());
  });
}
