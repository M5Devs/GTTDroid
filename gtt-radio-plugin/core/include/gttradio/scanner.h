/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_SCANNER_H
#define GTTRADIO_SCANNER_H

#include <cstdint>
#include <string>
#include <vector>

namespace gttradio {

struct Track {
  std::string path;     /* as returned by the filesystem walk */
  std::string name;     /* file name without directories */
  std::string relative; /* path below the scan root, '/' separated */
  std::uint64_t size = 0;
  std::int64_t mtime_ms = 0; /* last write time, ms since the Unix epoch */
};

struct ScanOptions {
  bool recursive = true;
  bool include_mp3 = true;
  bool include_wav = true;
  bool include_ogg = true;
  bool skip_hidden = true;
  std::uint64_t min_bytes = 512; /* smaller files are treated as broken */
  std::size_t max_warnings = 200;
};

struct ScanResult {
  std::vector<Track> tracks;
  std::vector<std::string> warnings;
  std::uint64_t total_bytes = 0;
  bool ok = true; /* false when root is not a readable directory */
  std::string error;
};

/* Recursively (or not) collects playable files, sorted byte-wise by path. */
ScanResult ScanFolder(const std::string& root, const ScanOptions& options);

std::string ExtensionLower(const std::string& path);
bool IsHiddenName(const std::string& name);
bool HasAudioExtension(const std::string& path, const ScanOptions& options);

}  // namespace gttradio

#endif /* GTTRADIO_SCANNER_H */
