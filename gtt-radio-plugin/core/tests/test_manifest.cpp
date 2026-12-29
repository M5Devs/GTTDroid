/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/manifest.h"

#include <string>
#include <vector>

#include "test_util.h"

using namespace gttradio;

namespace {

Manifest MakeManifest(std::initializer_list<ManifestEntry> entries) {
  Manifest manifest;
  manifest.SetEntries(std::vector<ManifestEntry>(entries));
  return manifest;
}

}  // namespace

void AddManifestTests(gtttest::Suite* suite) {
  suite->Add("manifest/serialize roundtrip keeps tricky names", []() {
    Manifest manifest = MakeManifest({
        {"a.mp3", 100, 1000},
        {"sub/b\twith\ttabs.mp3", 200, 2000},
        {"sub/c\\backslash.mp3", 300, 3000},
    });
    std::vector<std::string> warnings;
    Manifest parsed = Manifest::Parse(manifest.Serialize(), &warnings);
    CHECK(warnings.empty());
    CHECK_EQ(parsed.Size(), 3u);
    CHECK_EQ(parsed.Entries()[0].name, std::string("a.mp3"));
    CHECK_EQ(parsed.Entries()[1].name, std::string("sub/b\twith\ttabs.mp3"));
    CHECK_EQ(parsed.Entries()[2].name, std::string("sub/c\\backslash.mp3"));
    CHECK_EQ(parsed.Entries()[2].size, 300u);
    CHECK_EQ(parsed.Entries()[2].mtime_ms, 3000);
    CHECK(parsed.Find("a.mp3") != nullptr);
    CHECK(parsed.Find("missing.mp3") == nullptr);
  });

  suite->Add("manifest/parse warns on malformed lines", []() {
    std::vector<std::string> warnings;
    Manifest parsed = Manifest::Parse(
        "gttradio-manifest 1\n"
        "broken line\n"
        "10\t20\tgood.mp3\n"
        "x\ty\tbad-size.mp3\n",
        &warnings);
    CHECK_EQ(parsed.Size(), 2u);
    CHECK_EQ(warnings.size(), 1u);
    const ManifestEntry* bad = parsed.Find("bad-size.mp3");
    CHECK(bad != nullptr);
    CHECK_EQ(bad->size, 0u); /* strtoull stops at 'x' */
  });

  suite->Add("manifest/parse tolerates a missing header", []() {
    std::vector<std::string> warnings;
    Manifest parsed = Manifest::Parse("10\t20\ta.mp3\n", &warnings);
    CHECK_EQ(parsed.Size(), 1u);
    CHECK_EQ(warnings.size(), 1u);
  });

  suite->Add("manifest/diff classifies changes", []() {
    const Manifest previous = MakeManifest({
        {"keep.mp3", 10, 100},
        {"gone.mp3", 20, 200},
        {"edit.mp3", 30, 300},
    });
    const Manifest current = MakeManifest({
        {"keep.mp3", 10, 100},
        {"new.mp3", 40, 400},
        {"edit.mp3", 31, 300},
    });
    const ManifestDiff diff = DiffManifests(previous, current);
    CHECK_EQ(diff.added.size(), 1u);
    CHECK_EQ(diff.added[0], std::string("new.mp3"));
    CHECK_EQ(diff.removed.size(), 1u);
    CHECK_EQ(diff.removed[0], std::string("gone.mp3"));
    CHECK_EQ(diff.modified.size(), 1u);
    CHECK_EQ(diff.modified[0], std::string("edit.mp3"));
    CHECK_EQ(diff.Total(), 3u);
    CHECK_EQ(diff.Summary(), std::string("+1 new, -1 removed, ~1 modified"));
  });

  suite->Add("manifest/unchanged diff is empty", []() {
    const Manifest manifest = MakeManifest({{"a.mp3", 1, 2}});
    const ManifestDiff diff = DiffManifests(manifest, manifest);
    CHECK(diff.Empty());
    CHECK_EQ(diff.Summary(), std::string("up to date"));
  });

  suite->Add("manifest/save and load", []() {
    gtttest::TempDir dir("manifest");
    const auto path = (dir.path() / "gtt_radio.manifest").string();
    Manifest manifest = MakeManifest({{"track_01.mp3", 5, 6}});
    std::string error;
    CHECK(manifest.Save(path, &error));
    CHECK(error.empty());

    Manifest loaded;
    std::vector<std::string> warnings;
    CHECK(loaded.Load(path, &warnings, &error));
    CHECK_EQ(loaded.Size(), 1u);
    CHECK_EQ(loaded.Entries()[0].name, std::string("track_01.mp3"));
  });

  suite->Add("manifest/rescan detects added removed and modified", []() {
    gtttest::TempDir dir("manifest-rescan");
    const auto root = dir.path();
    gtttest::WriteFile(root / "a.mp3", std::string(600, 'a'));
    gtttest::WriteFile(root / "b.mp3", std::string(600, 'b'));
    gtttest::WriteFile(root / "sub" / "c.mp3", std::string(600, 'c'));

    ScanOptions options;
    options.min_bytes = 0;

    const RescanResult first = RescanFolder(root.string(), nullptr, options);
    CHECK(first.ok);
    CHECK(first.baseline);
    CHECK(first.Changed());
    CHECK_EQ(first.scan.tracks.size(), 3u);
    CHECK_EQ(first.manifest.Size(), 3u);

    const RescanResult unchanged =
        RescanFolder(root.string(), &first.manifest, options);
    CHECK(unchanged.ok);
    CHECK(!unchanged.Changed());
    CHECK(unchanged.diff.Empty());

    std::filesystem::remove(root / "b.mp3");
    gtttest::WriteFile(root / "new.mp3", std::string(700, 'n'));
    gtttest::WriteFile(root / "a.mp3", std::string(900, 'a'));

    const RescanResult changed =
        RescanFolder(root.string(), &first.manifest, options);
    CHECK(changed.ok);
    CHECK(changed.Changed());
    CHECK_EQ(changed.diff.added.size(), 1u);
    CHECK_EQ(changed.diff.added[0], std::string("new.mp3"));
    CHECK_EQ(changed.diff.removed.size(), 1u);
    CHECK_EQ(changed.diff.removed[0], std::string("b.mp3"));
    CHECK_EQ(changed.diff.modified.size(), 1u);
    CHECK_EQ(changed.diff.modified[0], std::string("a.mp3"));
  });

  suite->Add("manifest/rescan reports a missing folder", []() {
    ScanOptions options;
    const RescanResult result =
        RescanFolder("/definitely/not/here", nullptr, options);
    CHECK(!result.ok);
    CHECK(!result.error.empty());
    CHECK(result.baseline);
  });
}
