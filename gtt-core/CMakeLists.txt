# GTTDroid - gtt-core
# Copyright (C) 2026 GTTDroid contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)

project(GTTCore VERSION 0.1.0 LANGUAGES C CXX)

option(GTT_BUILD_CLI "Build the gtt-cli command line tool" ON)
option(GTT_BUILD_TESTS "Build the unit tests" ON)
option(GTT_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(GTT_SOURCES
  src/gtt_error.c
  src/gtt_crc32.c
  src/gtt_internal.c
  src/io/gtt_stream.c
  src/io/gtt_mem.c
  src/io/gtt_file.c
  src/io/gtt_dir.c
  src/io/gtt_window.c
  src/zip_obb/gtt_zip_parse.c
  src/zip_obb/gtt_zip_lookup.c
  src/zip_obb/gtt_zip_patch.c
  src/osw/gtt_osw.c
  src/osw/gtt_osw_pack.c
  src/osw/gtt_osw_unpack.c
  src/osw/gtt_audio.c
  src/osw/gtt_id3.c
  src/osw/gtt_osw_rebuild.c
)

add_library(gtt_core STATIC ${GTT_SOURCES})
add_library(GTT::Core ALIAS gtt_core)

target_include_directories(gtt_core
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/io
)

target_compile_definitions(gtt_core PRIVATE
  _DEFAULT_SOURCE
  _FILE_OFFSET_BITS=64
)

if(MSVC)
  target_compile_definitions(gtt_core PRIVATE _CRT_SECURE_NO_WARNINGS)
  target_compile_options(gtt_core PRIVATE /W4)
else()
  target_compile_options(gtt_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(GTT_WARNINGS_AS_ERRORS)
  if(MSVC)
    target_compile_options(gtt_core PRIVATE /WX)
  else()
    target_compile_options(gtt_core PRIVATE -Werror)
  endif()
endif()

set_target_properties(gtt_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(GTT_BUILD_CLI)
  add_executable(gtt-cli cli/main.cpp)
  target_link_libraries(gtt-cli PRIVATE gtt_core)
  if(MSVC)
    target_compile_options(gtt-cli PRIVATE /W4)
    if(GTT_WARNINGS_AS_ERRORS)
      target_compile_options(gtt-cli PRIVATE /WX)
    endif()
  else()
    target_compile_options(gtt-cli PRIVATE -Wall -Wextra)
    if(GTT_WARNINGS_AS_ERRORS)
      target_compile_options(gtt-cli PRIVATE -Werror)
    endif()
  endif()
endif()

if(GTT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

include(GNUInstallDirs)
install(TARGETS gtt_core ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/gtt DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
