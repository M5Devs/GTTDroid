/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gttradio/ini.h"

#include <cstdio>

namespace gttradio {
namespace {

bool IsSpace(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string Unquote(const std::string& value) {
  if (value.size() < 2 || value.front() != '"' || value.back() != '"') {
    return value;
  }
  std::string out;
  out.reserve(value.size() - 2);
  for (std::size_t i = 1; i + 1 < value.size(); ++i) {
    char c = value[i];
    if (c == '\\' && i + 2 < value.size()) {
      char next = value[++i];
      switch (next) {
        case 'n':
          out += '\n';
          break;
        case 't':
          out += '\t';
          break;
        case '\\':
          out += '\\';
          break;
        case '"':
          out += '"';
          break;
        default:
          out += '\\';
          out += next;
          break;
      }
      continue;
    }
    out += c;
  }
  return out;
}

bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    char ca = a[i];
    char cb = b[i];
    if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
    if (ca != cb) {
      return false;
    }
  }
  return true;
}

void Warn(std::vector<std::string>* warnings, int line, const char* what) {
  if (warnings == nullptr) {
    return;
  }
  if (warnings->size() >= 200) {
    return;
  }
  char buf[160];
  std::snprintf(buf, sizeof(buf), "gtt_radio.ini line %d: %s", line, what);
  warnings->push_back(buf);
}

}  // namespace

std::string Ini::Trim(std::string_view text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && IsSpace(text[begin])) {
    ++begin;
  }
  while (end > begin && IsSpace(text[end - 1])) {
    --end;
  }
  return std::string(text.substr(begin, end - begin));
}

std::string Ini::LowerAscii(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return out;
}

std::string Ini::QuoteIfNeeded(const std::string& value) {
  bool need = value.empty();
  for (char c : value) {
    if (c == '"' || c == '\\' || c == '\n' || c == '\t' || c == ';' ||
        c == '#' || c == '[' || c == ']' || c == '=') {
      need = true;
      break;
    }
  }
  if (!need && (IsSpace(value.front()) || IsSpace(value.back()))) {
    need = true;
  }
  if (!need) {
    return value;
  }
  std::string out = "\"";
  for (char c : value) {
    switch (c) {
      case '\\':
        out += "\\\\";
        break;
      case '"':
        out += "\\\"";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        out += c;
        break;
    }
  }
  out += '"';
  return out;
}

Ini Ini::Parse(std::string_view text, std::vector<std::string>* warnings) {
  Ini doc;
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
      static_cast<unsigned char>(text[1]) == 0xBB &&
      static_cast<unsigned char>(text[2]) == 0xBF) {
    text.remove_prefix(3);
  }

  std::string section;
  std::size_t pos = 0;
  int line_no = 0;
  while (pos < text.size()) {
    std::size_t newline = text.find('\n', pos);
    std::string_view raw = newline == std::string_view::npos
                               ? text.substr(pos)
                               : text.substr(pos, newline - pos);
    pos = newline == std::string_view::npos ? text.size() : newline + 1;
    ++line_no;
    if (!raw.empty() && raw.back() == '\r') {
      raw.remove_suffix(1);
    }

    std::string trimmed = Trim(raw);
    Entry entry;
    if (trimmed.empty()) {
      entry.kind = Kind::kBlank;
      doc.entries_.push_back(entry);
      continue;
    }
    if (trimmed[0] == ';' || trimmed[0] == '#') {
      entry.kind = Kind::kComment;
      entry.raw = std::string(raw);
      doc.entries_.push_back(entry);
      continue;
    }
    if (trimmed[0] == '[') {
      std::size_t close = trimmed.find(']');
      if (close == std::string::npos) {
        Warn(warnings, line_no, "unterminated section header");
        entry.kind = Kind::kComment;
        entry.raw = std::string(raw);
        doc.entries_.push_back(entry);
        continue;
      }
      section = Trim(trimmed.substr(1, close - 1));
      entry.kind = Kind::kSection;
      entry.section = section;
      doc.entries_.push_back(entry);
      continue;
    }
    std::size_t equals = trimmed.find('=');
    if (equals == std::string::npos) {
      Warn(warnings, line_no, "line is neither a section, a comment nor key=value");
      entry.kind = Kind::kComment;
      entry.raw = std::string(raw);
      doc.entries_.push_back(entry);
      continue;
    }
    entry.kind = Kind::kKeyValue;
    entry.section = section;
    entry.key = Trim(trimmed.substr(0, equals));
    entry.value = Unquote(Trim(trimmed.substr(equals + 1)));
    if (entry.key.empty()) {
      Warn(warnings, line_no, "empty key");
    }
    doc.entries_.push_back(entry);
  }
  return doc;
}

std::string Ini::Serialize() const {
  std::string out;
  for (const Entry& entry : entries_) {
    switch (entry.kind) {
      case Kind::kSection:
        out += '[';
        out += entry.section;
        out += "]\n";
        break;
      case Kind::kKeyValue:
        out += entry.key;
        out += '=';
        out += QuoteIfNeeded(entry.value);
        out += '\n';
        break;
      case Kind::kComment:
        out += entry.raw;
        out += '\n';
        break;
      case Kind::kBlank:
        out += '\n';
        break;
    }
  }
  return out;
}

bool Ini::Has(const std::string& section, const std::string& key) const {
  for (auto it = entries_.rbegin(); it != entries_.rend(); ++it) {
    if (it->kind == Kind::kKeyValue && EqualsIgnoreCase(it->section, section) &&
        EqualsIgnoreCase(it->key, key)) {
      return true;
    }
  }
  return false;
}

std::string Ini::Get(const std::string& section, const std::string& key,
                     const std::string& fallback) const {
  for (auto it = entries_.rbegin(); it != entries_.rend(); ++it) {
    if (it->kind == Kind::kKeyValue && EqualsIgnoreCase(it->section, section) &&
        EqualsIgnoreCase(it->key, key)) {
      return it->value;
    }
  }
  return fallback;
}

long long Ini::GetInt(const std::string& section, const std::string& key,
                      long long fallback, long long min_value,
                      long long max_value) const {
  std::string raw = Get(section, key, std::string());
  if (raw.empty()) {
    return fallback;
  }
  char* end = nullptr;
  long long value = std::strtoll(raw.c_str(), &end, 10);
  if (end == raw.c_str()) {
    return fallback;
  }
  while (*end == ' ' || *end == '\t') {
    ++end;
  }
  if (*end != '\0') {
    return fallback;
  }
  if (value < min_value) {
    value = min_value;
  }
  if (value > max_value) {
    value = max_value;
  }
  return value;
}

bool Ini::GetBool(const std::string& section, const std::string& key,
                  bool fallback) const {
  std::string raw = LowerAscii(Get(section, key, std::string()));
  if (raw == "1" || raw == "true" || raw == "yes" || raw == "on") {
    return true;
  }
  if (raw == "0" || raw == "false" || raw == "no" || raw == "off") {
    return false;
  }
  return fallback;
}

void Ini::Set(const std::string& section, const std::string& key,
              const std::string& value) {
  for (auto it = entries_.rbegin(); it != entries_.rend(); ++it) {
    if (it->kind == Kind::kKeyValue && EqualsIgnoreCase(it->section, section) &&
        EqualsIgnoreCase(it->key, key)) {
      it->value = value;
      return;
    }
  }

  /* Insert after the last entry of the section, or append the section. */
  std::size_t insert_at = entries_.size();
  bool found_section = false;
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    if (entries_[i].kind == Kind::kSection &&
        EqualsIgnoreCase(entries_[i].section, section)) {
      found_section = true;
    }
    if (found_section &&
        (entries_[i].kind == Kind::kSection || entries_[i].kind == Kind::kBlank ||
         entries_[i].kind == Kind::kComment ||
         EqualsIgnoreCase(entries_[i].section, section))) {
      if (entries_[i].kind == Kind::kSection &&
          !EqualsIgnoreCase(entries_[i].section, section)) {
        break;
      }
      insert_at = i + 1;
    }
  }

  Entry entry;
  entry.kind = Kind::kKeyValue;
  entry.section = section;
  entry.key = key;
  entry.value = value;

  if (!found_section) {
    Entry header;
    header.kind = Kind::kSection;
    header.section = section;
    if (!entries_.empty() && entries_.back().kind != Kind::kBlank) {
      Entry blank;
      entries_.push_back(blank);
    }
    entries_.push_back(header);
    entries_.push_back(entry);
    return;
  }
  entries_.insert(entries_.begin() + static_cast<std::ptrdiff_t>(insert_at),
                  entry);
}

}  // namespace gttradio
