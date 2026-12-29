/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/scanner.h"

#include <algorithm>
#include <chrono>
#include <filesystem>

namespace gttradio {
namespace fs = std::filesystem;
namespace {

void AddWarning(ScanResult* result, const ScanOptions& options,
                const std::string& text) {
  if (result->warnings.size() >= options.max_warnings) {
    return;
  }
  result->warnings.push_back(text);
}

std::int64_t MTimeMs(const fs::path& path) {
  std::error_code ec;
  const auto file_time = fs::last_write_time(path, ec);
  if (ec) {
    return 0;
  }
  const auto system_time = std::chrono::time_point_cast<std::chrono::milliseconds>(
      file_time - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
  return system_time.time_since_epoch().count();
}

bool IsDirectory(const fs::directory_entry& entry) {
  std::error_code ec;
  return entry.is_directory(ec);
}

void Consider(const fs::directory_entry& entry, const fs::path& root,
              const ScanOptions& options, ScanResult* result) {
  std::error_code ec;
  if (entry.is_symlink(ec)) {
    return;
  }
  if (IsDirectory(entry)) {
    return;
  }
  if (!entry.is_regular_file(ec)) {
    return;
  }
  std::string path = entry.path().string();
  if (!HasAudioExtension(path, options)) {
    return;
  }
  std::uint64_t size = entry.file_size(ec);
  if (ec) {
    AddWarning(result, options, "cannot stat '" + path + "': " + ec.message());
    return;
  }
  if (size < options.min_bytes) {
    AddWarning(result, options,
               "skipped small or empty file '" + path + "' (" +
                   std::to_string(size) + " bytes)");
    return;
  }
  Track track;
  track.path = std::move(path);
  track.name = entry.path().filename().string();
  std::error_code relative_ec;
  const fs::path relative = fs::relative(entry.path(), root, relative_ec);
  track.relative = relative_ec ? track.name : relative.generic_string();
  track.size = size;
  track.mtime_ms = MTimeMs(entry.path());
  result->tracks.push_back(std::move(track));
}

}  // namespace

std::string ExtensionLower(const std::string& path) {
  std::size_t slash = path.find_last_of("/\\");
  std::size_t dot = path.find_last_of('.');
  if (dot == std::string::npos || (slash != std::string::npos && dot < slash) ||
      dot + 1 >= path.size()) {
    return std::string();
  }
  std::string ext = path.substr(dot + 1);
  for (char& c : ext) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return ext;
}

bool IsHiddenName(const std::string& name) {
  return !name.empty() && name[0] == '.' && name != "." && name != "..";
}

bool HasAudioExtension(const std::string& path, const ScanOptions& options) {
  std::string ext = ExtensionLower(path);
  if (ext == "mp3") {
    return options.include_mp3;
  }
  if (ext == "wav") {
    return options.include_wav;
  }
  if (ext == "ogg") {
    return options.include_ogg;
  }
  return false;
}

ScanResult ScanFolder(const std::string& root, const ScanOptions& options) {
  ScanResult result;
  std::error_code ec;
  fs::path root_path(root);
  if (root.empty() || !fs::is_directory(root_path, ec)) {
    result.ok = false;
    result.error = "not a readable directory: '" + root + "'";
    return result;
  }

  if (options.recursive) {
    fs::recursive_directory_iterator it(
        root_path, fs::directory_options::skip_permission_denied, ec);
    fs::recursive_directory_iterator end;
    while (it != end) {
      if (ec) {
        AddWarning(&result, options, "directory scan: " + ec.message());
        ec.clear();
        it.increment(ec);
        continue;
      }
      fs::directory_entry entry = *it;
      if (options.skip_hidden && IsHiddenName(entry.path().filename().string())) {
        if (IsDirectory(entry)) {
          it.disable_recursion_pending();
        }
        it.increment(ec);
        continue;
      }
      Consider(entry, root_path, options, &result);
      it.increment(ec);
    }
  } else {
    fs::directory_iterator it(root_path,
                              fs::directory_options::skip_permission_denied, ec);
    fs::directory_iterator end;
    while (it != end) {
      if (ec) {
        AddWarning(&result, options, "directory scan: " + ec.message());
        ec.clear();
        it.increment(ec);
        continue;
      }
      fs::directory_entry entry = *it;
      if (!options.skip_hidden ||
          !IsHiddenName(entry.path().filename().string())) {
        Consider(entry, root_path, options, &result);
      }
      it.increment(ec);
    }
  }

  std::sort(result.tracks.begin(), result.tracks.end(),
            [](const Track& a, const Track& b) { return a.path < b.path; });
  for (const Track& track : result.tracks) {
    result.total_bytes += track.size;
  }
  return result;
}

}  // namespace gttradio
