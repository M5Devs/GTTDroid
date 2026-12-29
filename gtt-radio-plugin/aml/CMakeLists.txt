#
# GTTDroid - gtt-radio-plugin (AML adapter, NDK CMake build)
# Copyright (C) 2026 GTTDroid contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Example:
#   cmake -S gtt-radio-plugin/aml -B build-aml \
#     -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
#     -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-21
#
cmake_minimum_required(VERSION 3.16)
project(gtt_radio_aml LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../core
                 ${CMAKE_BINARY_DIR}/gttradio_core)

add_library(gttradio SHARED
  src/main.cpp
  src/aml_audio_output.cpp
  src/gtasa_hooks.cpp
  include/mod/logger.cpp
)
target_compile_definitions(gttradio PRIVATE DONT_USE_STB DONT_IMPLEMENT_STB)
target_include_directories(gttradio PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(gttradio PRIVATE gttradio_core log)
