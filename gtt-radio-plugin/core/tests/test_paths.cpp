/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/paths.h"

#include "test_util.h"

using namespace gttradio;

void AddPathTests(gtttest::Suite* suite) {
  suite->Add("paths/join", []() {
    CHECK_EQ(JoinPath("/sdcard", "Music"), std::string("/sdcard/Music"));
    CHECK_EQ(JoinPath("/sdcard/", "Music"), std::string("/sdcard/Music"));
    CHECK_EQ(JoinPath("", "Music"), std::string("Music"));
    CHECK_EQ(JoinPath("/sdcard", ""), std::string("/sdcard"));
  });

  suite->Add("paths/dirname and basename", []() {
    CHECK_EQ(DirName("/a/b/c.mp3"), std::string("/a/b"));
    CHECK_EQ(BaseName("/a/b/c.mp3"), std::string("c.mp3"));
    CHECK_EQ(DirName("c.mp3"), std::string(""));
    CHECK_EQ(BaseName("c.mp3"), std::string("c.mp3"));
    CHECK_EQ(BaseName("/a/b/"), std::string(""));
  });

  suite->Add("paths/normalize", []() {
    CHECK_EQ(NormalizeSlashes("/a//b///c/"), std::string("/a/b/c"));
    CHECK_EQ(NormalizeSlashes("a\\b\\c"), std::string("a/b/c"));
    CHECK_EQ(NormalizeSlashes("/"), std::string("/"));
    CHECK_EQ(NormalizeSlashes(""), std::string(""));
  });

  suite->Add("paths/absolute", []() {
    CHECK(IsAbsolutePath("/sdcard/x"));
    CHECK(IsAbsolutePath("C:\\x"));
    CHECK(!IsAbsolutePath("relative/x"));
    CHECK(!IsAbsolutePath(""));
  });
}
