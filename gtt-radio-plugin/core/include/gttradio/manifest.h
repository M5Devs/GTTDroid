/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_MANIFEST_H
#define GTTRADIO_MANIFEST_H

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "gttradio/scanner.h"

namespace gttradio {

/*
 * Lightweight folder snapshot (relative name, size, mtime) used to decide
 * whether a folder changed since the last sync. Comparing manifests is cheap
 * and avoids probing/repacking untouched files on low-end devices.
 */
struct ManifestEntry {
  std::string name; /* path below the radio folder, '/' separated */
  std::uint64_t size = 0;
  std::int64_t mtime_ms = 0;
};

class Manifest {
 public:
  bool Empty() const { return entries_.empty(); }
  std::size_t Size() const { return entries_.size(); }
  const std::vector<ManifestEntry>& Entries() const { return entries_; }
  void SetEntries(std::vector<ManifestEntry> entries);

  const ManifestEntry* Find(const std::string& name) const;

  /* Text format: "gttradio-manifest 1" then "size\tmtime\tname" lines. */
  std::string Serialize() const;
  static Manifest Parse(std::string_view text,
                        std::vector<std::string>* warnings = nullptr);

  bool Load(const std::string& path, std::vector<std::string>* warnings,
            std::string* error);
  bool Save(const std::string& path, std::string* error) const;

 private:
  std::vector<ManifestEntry> entries_;
};

struct ManifestDiff {
  std::vector<std::string> added;
  std::vector<std::string> removed;
  std::vector<std::string> modified;

  bool Empty() const {
    return added.empty() && removed.empty() && modified.empty();
  }
  std::size_t Total() const {
    return added.size() + removed.size() + modified.size();
  }
  /* ASCII summary for logs, e.g. "+2 new, -1 removed, ~1 modified". */
  std::string Summary() const;
};

Manifest ManifestFromScan(const ScanResult& scan);
ManifestDiff DiffManifests(const Manifest& previous, const Manifest& current);

struct RescanResult {
  bool ok = false;
  std::string error;
  ScanResult scan;
  Manifest manifest;
  ManifestDiff diff;
  bool baseline = false; /* true when there was no previous manifest */

  bool Changed() const { return baseline || !diff.Empty(); }
};

/*
 * Scans [folder] and diffs it against [previous] (null = first run).
 * The caller decides whether to rebuild a playlist or repack an archive.
 */
RescanResult RescanFolder(const std::string& folder, const Manifest* previous,
                          const ScanOptions& options);

}  // namespace gttradio

#endif /* GTTRADIO_MANIFEST_H */
