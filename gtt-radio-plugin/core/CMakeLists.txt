#
# GTTDroid - gtt-radio-plugin
# Copyright (C) 2026 GTTDroid contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
add_library(gttradio_core STATIC
  src/config.cpp
  src/ini.cpp
  src/manifest.cpp
  src/paths.cpp
  src/player.cpp
  src/playlist.cpp
  src/scanner.cpp
  src/version.cpp
)
target_include_directories(gttradio_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_compile_features(gttradio_core PUBLIC cxx_std_17)

if(MSVC)
  target_compile_options(gttradio_core PRIVATE /W4)
else()
  target_compile_options(gttradio_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
