#
# GTTDroid - app-android JNI bridge
# Copyright (C) 2026 GTTDroid contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Compiles gtt-core and the gtt-radio-plugin core straight from the repo:
# no copies, no prebuilt binaries.
#
cmake_minimum_required(VERSION 3.22)
project(gttdroid_jni C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(GTT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GTT_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(GTT_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)

# The converter is pure CPU: minimp3 plus shine at -O0 is several times
# slower, and a 53 MB track already runs for minutes on a Helio P35. Optimise
# the C code in every variant, Debug included; the JNI glue stays debuggable.
if(NOT CMAKE_BUILD_TYPE OR CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_compile_options(-O2)
endif()

set(GTT_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../gtt-core)
set(GTT_RADIO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../gtt-radio-plugin/core)

add_subdirectory(${GTT_ROOT} gtt-core)
add_subdirectory(${GTT_RADIO_ROOT} gtt-radio-core)

# gtt-core opens files with stdio and asks for 64-bit offsets
# (_FILE_OFFSET_BITS=64). On 32-bit bionic that selects the off64 signatures,
# which bionic only declares and exports from API 24: at android-21 there is no
# prototype (implicit-declaration error) and the API 21 `fseeko` symbol takes a
# 32-bit offset, so binding to it would silently truncate past 2 GB.
#
# The shim below supplies `fseeko`/`ftello` for that one configuration with the
# 64-bit signature the callers already use. It refuses offsets that do not fit
# in a 32-bit `long` with EOVERFLOW, so a stream past 2 GB fails loudly as
# GTT_ERR_IO instead of seeking to the wrong place. Nothing in the app puts a
# 2 GB file through a stdio stream: OBBs are read through fd_stream.cpp
# (pread/pwrite on the descriptor), only the station archive and folder files go
# through gtt_file_*, and they are tens of megabytes.
if(ANDROID AND CMAKE_SYSTEM_VERSION LESS 24 AND NOT ANDROID_ABI STREQUAL "arm64-v8a")
  target_compile_options(gtt_core PRIVATE
    -include ${CMAKE_CURRENT_SOURCE_DIR}/stdio_off64_compat.h)
endif()

add_library(gttdroid SHARED
  fd_stream.cpp
  jni_bridge.cpp
  stdio_off64_compat.c
)

target_include_directories(gttdroid PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(gttdroid PRIVATE -Wall -Wextra)
target_link_libraries(gttdroid PRIVATE gtt_core gttradio_core android log)
