/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_INI_H
#define GTTRADIO_INI_H

#include <string>
#include <string_view>
#include <vector>

namespace gttradio {

/*
 * Small INI document that keeps comments, blank lines and unknown keys so a
 * user-edited file survives a rewrite by the app or the plugin.
 *
 * Accepted syntax: `;` or `#` comment lines, `[section]`, `key = value`.
 * Values may be double quoted (\" \\ \n \t escapes are decoded); unquoted
 * values keep every byte except surrounding whitespace. Duplicate keys: the
 * last one wins when reading, updates touch that same line.
 */
class Ini {
 public:
  enum class Kind { kSection, kKeyValue, kComment, kBlank };

  struct Entry {
    Kind kind = Kind::kBlank;
    std::string section; /* for kKeyValue: owning section ("" = global) */
    std::string key;
    std::string value;
    std::string raw; /* original text for comments */
  };

  static Ini Parse(std::string_view text,
                   std::vector<std::string>* warnings = nullptr);

  std::string Serialize() const;

  bool Has(const std::string& section, const std::string& key) const;
  std::string Get(const std::string& section, const std::string& key,
                  const std::string& fallback) const;
  long long GetInt(const std::string& section, const std::string& key,
                   long long fallback, long long min_value,
                   long long max_value) const;
  bool GetBool(const std::string& section, const std::string& key,
               bool fallback) const;

  /* Replaces the last matching line, or appends to the section (creating it
   * at the end of the document when needed). */
  void Set(const std::string& section, const std::string& key,
           const std::string& value);

  const std::vector<Entry>& entries() const { return entries_; }

  static std::string QuoteIfNeeded(const std::string& value);
  static std::string Trim(std::string_view text);
  static std::string LowerAscii(std::string_view text);

 private:
  std::vector<Entry> entries_;
};

}  // namespace gttradio

#endif /* GTTRADIO_INI_H */
