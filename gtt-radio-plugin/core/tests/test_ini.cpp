/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/ini.h"

#include <string>
#include <vector>

#include "test_util.h"

using gttradio::Ini;

void AddIniTests(gtttest::Suite* suite) {
  suite->Add("ini/parses sections keys and comments", []() {
    Ini ini = Ini::Parse(
        "; header comment\n"
        "[station]\n"
        "name = My Station\n"
        "volume=55\n"
        "\n"
        "# trailing comment\n"
        "[folder]\n"
        "path=/sdcard/Music/Mahraganat\n");
    CHECK_EQ(ini.Get("station", "name", ""), std::string("My Station"));
    CHECK_EQ(ini.Get("station", "volume", ""), std::string("55"));
    CHECK_EQ(ini.Get("folder", "path", ""),
             std::string("/sdcard/Music/Mahraganat"));
    CHECK_EQ(ini.Get("folder", "missing", "fallback"),
             std::string("fallback"));
    CHECK(ini.Has("STATION", "NAME")); /* sections and keys are case-insensitive */
  });

  suite->Add("ini/last duplicate wins", []() {
    Ini ini = Ini::Parse("[a]\nk=1\nk=2\n");
    CHECK_EQ(ini.Get("a", "k", ""), std::string("2"));
  });

  suite->Add("ini/quoted values and escapes", []() {
    Ini ini = Ini::Parse(
        "[a]\n"
        "plain=\"hello world\"\n"
        "escaped=\"line\\nbreak\\t\\\"quoted\\\"\\\\\"\n"
        "empty=\"\"\n");
    CHECK_EQ(ini.Get("a", "plain", ""), std::string("hello world"));
    CHECK_EQ(ini.Get("a", "escaped", ""),
             std::string("line\nbreak\t\"quoted\"\\"));
    CHECK_EQ(ini.Get("a", "empty", "x"), std::string(""));
  });

  suite->Add("ini/crlf and bom", []() {
    Ini ini = Ini::Parse("\xEF\xBB\xBF[a]\r\nk=v\r\n");
    CHECK_EQ(ini.Get("a", "k", ""), std::string("v"));
  });

  suite->Add("ini/booleans and integers", []() {
    Ini ini = Ini::Parse(
        "[a]\nt1=1\nt2=true\nt3=YES\nf1=0\nf2=off\nn=42\nbad=abc\nlow=-5\n"
        "high=500\n");
    CHECK(ini.GetBool("a", "t1", false));
    CHECK(ini.GetBool("a", "t2", false));
    CHECK(ini.GetBool("a", "t3", false));
    CHECK(!ini.GetBool("a", "f1", true));
    CHECK(!ini.GetBool("a", "f2", true));
    CHECK(!ini.GetBool("a", "missing", false));
    CHECK_EQ(ini.GetInt("a", "n", 0, 0, 100), 42LL);
    CHECK_EQ(ini.GetInt("a", "bad", 7, 0, 100), 7LL);
    CHECK_EQ(ini.GetInt("a", "low", 0, 0, 100), 0LL);
    CHECK_EQ(ini.GetInt("a", "high", 0, 0, 100), 100LL);
    CHECK_EQ(ini.GetInt("a", "missing", 9, 0, 100), 9LL);
  });

  suite->Add("ini/malformed lines warn and survive", []() {
    std::vector<std::string> warnings;
    Ini ini = Ini::Parse("[broken\nnot a pair\nok=1\n", &warnings);
    CHECK_EQ(warnings.size(), 2u);
    CHECK_EQ(ini.Get("", "ok", ""), std::string("1"));
    CHECK(ini.Serialize().find("[broken") != std::string::npos);
  });

  suite->Add("ini/set updates in place and keeps order", []() {
    Ini ini = Ini::Parse("[a]\nk=1\n; keep me\n[b]\nx=2\n");
    ini.Set("a", "k", "9");
    std::string text = ini.Serialize();
    CHECK_EQ(ini.Get("a", "k", ""), std::string("9"));
    CHECK(text.find("; keep me") != std::string::npos);
    CHECK(text.find("[b]") < text.find("x=2"));
    CHECK_EQ(text, std::string("[a]\nk=9\n; keep me\n[b]\nx=2\n"));
  });

  suite->Add("ini/set appends missing keys and sections", []() {
    Ini ini = Ini::Parse("[a]\nk=1\n");
    ini.Set("a", "j", "2");
    ini.Set("c", "z", "3");
    const std::string text = ini.Serialize();
    CHECK_EQ(text, std::string("[a]\nk=1\nj=2\n\n[c]\nz=3\n"));
  });

  suite->Add("ini/quote roundtrip for tricky values", []() {
    Ini ini;
    const std::string tricky = "  spaced; # [] = \"quoted\" \\ back  ";
    ini.Set("s", "v", tricky);
    Ini again = Ini::Parse(ini.Serialize());
    CHECK_EQ(again.Get("s", "v", ""), tricky);
  });

  suite->Add("ini/empty document", []() {
    Ini ini = Ini::Parse("");
    CHECK_EQ(ini.Serialize(), std::string(""));
    CHECK(!ini.Has("a", "b"));
  });
}
