#
# GTTDroid - gtt-radio-plugin
# Copyright (C) 2026 GTTDroid contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
add_executable(gtt-radio-tests
  test_main.cpp
  test_config.cpp
  test_ini.cpp
  test_manifest.cpp
  test_paths.cpp
  test_player.cpp
  test_playlist.cpp
  test_scanner.cpp
)
target_link_libraries(gtt-radio-tests PRIVATE gttradio_core)
if(NOT MSVC)
  target_compile_options(gtt-radio-tests PRIVATE -Wall -Wextra)
endif()

add_test(NAME gtt-radio-core COMMAND gtt-radio-tests)
