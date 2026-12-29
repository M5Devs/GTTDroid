/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <chrono>
#include <cstring>
#include <fstream>
#include <random>

#include "test_util.h"

namespace gtttest {

int g_failures = 0;
int g_checks = 0;

int Suite::Run(const std::string& filter) {
  int failed_cases = 0;
  for (const Case& test : cases) {
    if (!filter.empty() && test.name.find(filter) == std::string::npos) {
      continue;
    }
    const int before = g_failures;
    std::cout << "[ RUN  ] " << test.name << "\n";
    test.fn();
    if (g_failures != before) {
      ++failed_cases;
      std::cout << "[ FAIL ] " << test.name << "\n";
    } else {
      std::cout << "[  OK  ] " << test.name << "\n";
    }
  }
  return failed_cases;
}

TempDir::TempDir(const std::string& tag) {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  std::random_device device;
  std::ostringstream name;
  name << "gttradio-" << tag << "-" << stamp << "-" << device();
  path_ = std::filesystem::temp_directory_path() / name.str();
  std::error_code ec;
  std::filesystem::create_directories(path_, ec);
}

TempDir::~TempDir() {
  std::error_code ec;
  std::filesystem::remove_all(path_, ec);
}

std::string ReadFile(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

void WriteFile(const std::filesystem::path& path, const std::string& data) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

}  // namespace gtttest

void AddIniTests(gtttest::Suite* suite);
void AddConfigTests(gtttest::Suite* suite);
void AddScannerTests(gtttest::Suite* suite);
void AddPlaylistTests(gtttest::Suite* suite);
void AddPlayerTests(gtttest::Suite* suite);
void AddManifestTests(gtttest::Suite* suite);
void AddPathTests(gtttest::Suite* suite);

int main(int argc, char** argv) {
  gtttest::Suite suite;
  AddIniTests(&suite);
  AddConfigTests(&suite);
  AddScannerTests(&suite);
  AddPlaylistTests(&suite);
  AddPlayerTests(&suite);
  AddManifestTests(&suite);
  AddPathTests(&suite);

  const std::string filter = argc > 1 ? argv[1] : std::string();
  const int failed_cases = suite.Run(filter);

  std::cout << "\n" << (gtttest::g_checks - gtttest::g_failures) << "/"
            << gtttest::g_checks << " checks passed, " << failed_cases << "/"
            << suite.cases.size() << " test cases failed\n";
  return failed_cases == 0 && gtttest::g_failures == 0 ? 0 : 1;
}
