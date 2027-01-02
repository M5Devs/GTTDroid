# GTTDroid - gtt-core
# Copyright (C) 2026 GTTDroid contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later

add_library(gtt_test_support STATIC
  gtt_test.c
  support/zip_builder.c
  support/mp3_stub.c
  support/window_stream.c
)
target_link_libraries(gtt_test_support PUBLIC gtt_core)
target_compile_definitions(gtt_test_support PUBLIC
  _DEFAULT_SOURCE
  _FILE_OFFSET_BITS=64
)
target_include_directories(gtt_test_support PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}/..
  ${CMAKE_CURRENT_SOURCE_DIR}/../src
  ${CMAKE_CURRENT_SOURCE_DIR}/../src/io
  ${CMAKE_CURRENT_SOURCE_DIR}/../src/osw
  ${CMAKE_CURRENT_SOURCE_DIR}/../src/audio
  ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/minimp3
  ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/shine
)
if(NOT MSVC)
  target_compile_options(gtt_test_support PRIVATE -Wall -Wextra)
  if(GTT_WARNINGS_AS_ERRORS)
    target_compile_options(gtt_test_support PRIVATE -Werror)
  endif()
endif()

function(gtt_add_test name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE gtt_test_support)
  if(MSVC)
    target_compile_options(${name} PRIVATE /W4)
    if(GTT_WARNINGS_AS_ERRORS)
      target_compile_options(${name} PRIVATE /WX)
    endif()
  else()
    target_compile_options(${name} PRIVATE -Wall -Wextra)
    if(GTT_WARNINGS_AS_ERRORS)
      target_compile_options(${name} PRIVATE -Werror)
    endif()
  endif()
  add_test(NAME ${name} COMMAND ${name})
endfunction()

gtt_add_test(gtt-test-crc32 test_crc32.c)
gtt_add_test(gtt-test-io test_io.c)
gtt_add_test(gtt-test-zip test_zip.c)
gtt_add_test(gtt-test-zip-large test_zip_large.c)
gtt_add_test(gtt-test-zip-deflate test_zip_deflate.c)
gtt_add_test(gtt-test-osw test_osw.c)
gtt_add_test(gtt-test-id3 test_id3.c)
gtt_add_test(gtt-test-window test_window.c)
gtt_add_test(gtt-test-obb test_obb.c)
gtt_add_test(gtt-test-rebuild test_rebuild_dedup.c)
gtt_add_test(gtt-test-convert test_convert.c)
gtt_add_test(gtt-test-profile test_profile_obb.c)

# Cross-checks against independent implementations (Python standard library).
find_program(GTT_PYTHON3 NAMES python3 python)
if(GTT_PYTHON3)
  if(TARGET gtt-cli)
    add_test(NAME gtt-python-zip
      COMMAND ${GTT_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/verify_zip.py
              $<TARGET_FILE:gtt-cli>)
    add_test(NAME gtt-python-osw
      COMMAND ${GTT_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/verify_osw.py
              $<TARGET_FILE:gtt-cli>)
    set_tests_properties(gtt-python-zip gtt-python-osw PROPERTIES
      ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
  endif()
else()
  message(STATUS "python3 not found: skipping the cross-implementation tests")
endif()

set_tests_properties(gtt-test-crc32 gtt-test-io gtt-test-zip gtt-test-osw gtt-test-id3
                     gtt-test-window gtt-test-obb gtt-test-rebuild gtt-test-convert
                     gtt-test-profile
  PROPERTIES TIMEOUT 300)
