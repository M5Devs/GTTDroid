/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/manifest.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <cstdlib>
#include <sstream>

namespace gttradio {
namespace {

constexpr const char* kHeader = "gttradio-manifest 1";

std::string Escape(const std::string& name) {
  std::string out;
  out.reserve(name.size());
  for (char c : name) {
    switch (c) {
      case '\\':
        out += "\\\\";
        break;
      case '\t':
        out += "\\t";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      default:
        out += c;
        break;
    }
  }
  return out;
}

std::string Unescape(const std::string& name) {
  std::string out;
  out.reserve(name.size());
  for (std::size_t i = 0; i < name.size(); ++i) {
    if (name[i] != '\\' || i + 1 >= name.size()) {
      out += name[i];
      continue;
    }
    const char next = name[++i];
    switch (next) {
      case 't':
        out += '\t';
        break;
      case 'n':
        out += '\n';
        break;
      case 'r':
        out += '\r';
        break;
      case '\\':
        out += '\\';
        break;
      default:
        out += '\\';
        out += next;
        break;
    }
  }
  return out;
}

void Warn(std::vector<std::string>* warnings, const std::string& text) {
  if (warnings != nullptr && warnings->size() < 200) {
    warnings->push_back(text);
  }
}

}  // namespace

void Manifest::SetEntries(std::vector<ManifestEntry> entries) {
  std::sort(entries.begin(), entries.end(),
            [](const ManifestEntry& a, const ManifestEntry& b) {
              return a.name < b.name;
            });
  entries_ = std::move(entries);
}

const ManifestEntry* Manifest::Find(const std::string& name) const {
  for (const ManifestEntry& entry : entries_) {
    if (entry.name == name) {
      return &entry;
    }
  }
  return nullptr;
}

std::string Manifest::Serialize() const {
  std::string out = kHeader;
  out += '\n';
  for (const ManifestEntry& entry : entries_) {
    out += std::to_string(entry.size);
    out += '\t';
    out += std::to_string(entry.mtime_ms);
    out += '\t';
    out += Escape(entry.name);
    out += '\n';
  }
  return out;
}

Manifest Manifest::Parse(std::string_view text, std::vector<std::string>* warnings) {
  Manifest manifest;
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
      static_cast<unsigned char>(text[1]) == 0xBB &&
      static_cast<unsigned char>(text[2]) == 0xBF) {
    text.remove_prefix(3);
  }

  bool header_seen = false;
  std::vector<ManifestEntry> entries;
  std::size_t position = 0;
  int line_number = 0;
  while (position < text.size()) {
    const std::size_t newline = text.find('\n', position);
    std::string_view line = newline == std::string_view::npos
                                ? text.substr(position)
                                : text.substr(position, newline - position);
    position = newline == std::string_view::npos ? text.size() : newline + 1;
    ++line_number;
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    if (line.empty()) {
      continue;
    }
    if (!header_seen) {
      header_seen = true;
      if (line == kHeader) {
        continue;
      }
      Warn(warnings, "manifest: missing or unknown header, trying to parse anyway");
    }
    const std::size_t first = line.find('\t');
    const std::size_t second = first == std::string_view::npos
                                   ? std::string_view::npos
                                   : line.find('\t', first + 1);
    if (first == std::string_view::npos || second == std::string_view::npos) {
      Warn(warnings, "manifest line " + std::to_string(line_number) +
                         ": expected size<TAB>mtime<TAB>name");
      continue;
    }
    ManifestEntry entry;
    entry.size = std::strtoull(std::string(line.substr(0, first)).c_str(), nullptr, 10);
    entry.mtime_ms = std::strtoll(
        std::string(line.substr(first + 1, second - first - 1)).c_str(), nullptr, 10);
    entry.name = Unescape(std::string(line.substr(second + 1)));
    if (entry.name.empty()) {
      Warn(warnings, "manifest line " + std::to_string(line_number) + ": empty name");
      continue;
    }
    entries.push_back(std::move(entry));
  }
  manifest.SetEntries(std::move(entries));
  return manifest;
}

bool Manifest::Load(const std::string& path, std::vector<std::string>* warnings,
                    std::string* error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    if (error != nullptr) {
      *error = "cannot open " + path;
    }
    return false;
  }
  std::ostringstream buffer;
  buffer << in.rdbuf();
  if (in.bad()) {
    if (error != nullptr) {
      *error = "cannot read " + path;
    }
    return false;
  }
  *this = Parse(buffer.str(), warnings);
  return true;
}

bool Manifest::Save(const std::string& path, std::string* error) const {
  const std::filesystem::path target(path);
  std::filesystem::path temp = target;
  temp += ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) {
      if (error != nullptr) {
        *error = "cannot write " + temp.string();
      }
      return false;
    }
    const std::string text = Serialize();
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.flush();
    if (!out) {
      if (error != nullptr) {
        *error = "short write on " + temp.string();
      }
      std::error_code ignored;
      std::filesystem::remove(temp, ignored);
      return false;
    }
  }
  std::error_code ec;
  std::filesystem::rename(temp, target, ec);
  if (ec) {
    std::error_code ignored;
    std::filesystem::remove(target, ignored);
    ec.clear();
    std::filesystem::rename(temp, target, ec);
  }
  if (ec) {
    if (error != nullptr) {
      *error = "cannot replace " + path + ": " + ec.message();
    }
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
    return false;
  }
  return true;
}

std::string ManifestDiff::Summary() const {
  std::string out;
  const auto append = [&out](const std::string& part) {
    if (!out.empty()) {
      out += ", ";
    }
    out += part;
  };
  if (!added.empty()) {
    append("+" + std::to_string(added.size()) + " new");
  }
  if (!removed.empty()) {
    append("-" + std::to_string(removed.size()) + " removed");
  }
  if (!modified.empty()) {
    append("~" + std::to_string(modified.size()) + " modified");
  }
  return out.empty() ? std::string("up to date") : out;
}

Manifest ManifestFromScan(const ScanResult& scan) {
  std::vector<ManifestEntry> entries;
  entries.reserve(scan.tracks.size());
  for (const Track& track : scan.tracks) {
    ManifestEntry entry;
    entry.name = track.relative.empty() ? track.name : track.relative;
    entry.size = track.size;
    entry.mtime_ms = track.mtime_ms;
    entries.push_back(std::move(entry));
  }
  Manifest manifest;
  manifest.SetEntries(std::move(entries));
  return manifest;
}

ManifestDiff DiffManifests(const Manifest& previous, const Manifest& current) {
  ManifestDiff diff;
  std::map<std::string, const ManifestEntry*> old_entries;
  for (const ManifestEntry& entry : previous.Entries()) {
    old_entries[entry.name] = &entry;
  }
  for (const ManifestEntry& entry : current.Entries()) {
    const auto found = old_entries.find(entry.name);
    if (found == old_entries.end()) {
      diff.added.push_back(entry.name);
      continue;
    }
    const ManifestEntry& old = *found->second;
    if (old.size != entry.size || old.mtime_ms != entry.mtime_ms) {
      diff.modified.push_back(entry.name);
    }
    old_entries.erase(found);
  }
  for (const auto& remaining : old_entries) {
    diff.removed.push_back(remaining.first);
  }
  return diff;
}

RescanResult RescanFolder(const std::string& folder, const Manifest* previous,
                          const ScanOptions& options) {
  RescanResult result;
  result.scan = ScanFolder(folder, options);
  result.ok = result.scan.ok;
  result.error = result.scan.error;
  result.manifest = ManifestFromScan(result.scan);
  if (previous == nullptr) {
    result.baseline = true;
  } else {
    result.diff = DiffManifests(*previous, result.manifest);
  }
  return result;
}

}  // namespace gttradio
