#
# GTTDroid - gtt-radio-plugin
# Copyright (C) 2026 GTTDroid contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
cmake_minimum_required(VERSION 3.16)
project(GTTRadioPlugin VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GTT_RADIO_SANITIZE "Build with ASan/UBSan" OFF)

if(GTT_RADIO_SANITIZE AND NOT MSVC)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

include(CTest)
add_subdirectory(core)

if(BUILD_TESTING)
  add_subdirectory(core/tests)
endif()

# The AML adapter needs the Android NDK toolchain and AML headers; it is built
# by Android.mk / NDK CMake from aml/ and never on the host.
