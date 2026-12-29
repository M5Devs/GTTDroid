/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_FILE_H
#define GTT_FILE_H

#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Host (desktop) stream backed by stdio. Not used by the Android build, where
 * SAF/Shizuku descriptors are wrapped by the app instead. Large-file offsets
 * are enabled through _FILE_OFFSET_BITS=64.
 */
typedef enum gtt_open_mode {
    GTT_OPEN_READ = 0,          /* "rb"   */
    GTT_OPEN_READ_WRITE = 1,    /* "r+b"  */
    GTT_OPEN_WRITE_TRUNCATE = 2 /* "w+b"  */
} gtt_open_mode;

gtt_status gtt_file_stream_open(const char *path, gtt_open_mode mode,
                                gtt_stream **out, gtt_error *err);

/* 1 when path exists and is a regular file, 0 otherwise. */
int gtt_file_exists(const char *path);

gtt_status gtt_file_size(const char *path, int64_t *out_size, gtt_error *err);

/* Creates parent directories of path (like `mkdir -p $(dirname path)`). */
gtt_status gtt_mkdir_parents(const char *path, gtt_error *err);

gtt_status gtt_mkdir(const char *path, gtt_error *err);

gtt_status gtt_remove_file(const char *path, gtt_error *err);

#ifdef __cplusplus
}
#endif

#endif /* GTT_FILE_H */
