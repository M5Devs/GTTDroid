/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_TEST_UTIL_H
#define GTTRADIO_TEST_UTIL_H

#include <filesystem>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace gtttest {

extern int g_failures;
extern int g_checks;

struct Case {
  std::string name;
  std::function<void()> fn;
};

struct Suite {
  std::vector<Case> cases;
  void Add(std::string name, std::function<void()> fn) {
    cases.push_back(Case{std::move(name), std::move(fn)});
  }
  int Run(const std::string& filter);
};

inline void Fail(const char* file, int line, const std::string& message) {
  ++g_failures;
  std::cerr << "    FAIL " << file << ":" << line << ": " << message << "\n";
}

/* Unique scratch directory removed by the destructor. */
class TempDir {
 public:
  explicit TempDir(const std::string& tag);
  ~TempDir();
  const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
};

std::string ReadFile(const std::filesystem::path& path);
void WriteFile(const std::filesystem::path& path, const std::string& data);

}  // namespace gtttest

#define CHECK(cond)                                        \
  do {                                                     \
    ++gtttest::g_checks;                                   \
    if (!(cond)) {                                         \
      gtttest::Fail(__FILE__, __LINE__, #cond);            \
    }                                                      \
  } while (0)

#define CHECK_EQ(actual, expected)                                          \
  do {                                                                      \
    ++gtttest::g_checks;                                                    \
    auto&& _gtt_a = (actual);                                               \
    auto&& _gtt_b = (expected);                                             \
    if (!(_gtt_a == _gtt_b)) {                                              \
      std::ostringstream _gtt_s;                                            \
      _gtt_s << #actual " == " #expected " (got '" << _gtt_a << "', want '" \
             << _gtt_b << "')";                                             \
      gtttest::Fail(__FILE__, __LINE__, _gtt_s.str());                      \
    }                                                                       \
  } while (0)

#define CHECK_NEAR(actual, expected, epsilon)                               \
  do {                                                                      \
    ++gtttest::g_checks;                                                    \
    double _gtt_a = static_cast<double>(actual);                            \
    double _gtt_b = static_cast<double>(expected);                          \
    double _gtt_d = _gtt_a - _gtt_b;                                        \
    if (_gtt_d < 0) _gtt_d = -_gtt_d;                                       \
    if (_gtt_d > (epsilon)) {                                               \
      std::ostringstream _gtt_s;                                            \
      _gtt_s << #actual " ~ " #expected " (got " << _gtt_a << ", want "     \
             << _gtt_b << ")";                                              \
      gtttest::Fail(__FILE__, __LINE__, _gtt_s.str());                      \
    }                                                                       \
  } while (0)

#endif /* GTTRADIO_TEST_UTIL_H */
