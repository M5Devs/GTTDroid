/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "gtt/gtt_file.h"
#include "gtt/gtt_osw.h"
#include "gtt_internal.h"

void gtt_osw_unpack_options_init(gtt_osw_unpack_options *opts) {
    if (opts == NULL) {
        return;
    }
    memset(opts, 0, sizeof(*opts));
    opts->overwrite = 0;
}

gtt_status gtt_osw_unpack(gtt_osw *osw, const char *dst_dir,
                          const gtt_osw_unpack_options *opts, gtt_error *err) {
    gtt_osw_unpack_options defaults;
    size_t i;
    size_t total;
    gtt_status st;

    if (osw == NULL || dst_dir == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid unpack arguments");
    }
    if (opts == NULL) {
        gtt_osw_unpack_options_init(&defaults);
        opts = &defaults;
    }
    st = gtt_mkdir(dst_dir, err);
    if (st != GTT_OK) {
        return st;
    }
    total = gtt_osw_count(osw);
    for (i = 0; i < total; i++) {
        const gtt_osw_entry *e = gtt_osw_entry_at(osw, i);
        char *path;
        size_t len;
        gtt_stream *file = NULL;

        if (!gtt_name_is_safe(e->name, strlen(e->name))) {
            return gtt_error_set(err, GTT_ERR_NAME, -1,
                                 "refusing unsafe entry name '%s'", e->name);
        }
        len = strlen(dst_dir) + strlen(e->name) + 2;
        path = (char *)malloc(len);
        if (path == NULL) {
            return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                                 "out of memory");
        }
        snprintf(path, len, "%s/%s", dst_dir, e->name);
        st = gtt_mkdir_parents(path, err);
        if (st == GTT_OK && !opts->overwrite && gtt_file_exists(path)) {
            st = gtt_error_set(err, GTT_ERR_EXISTS, -1,
                               "'%s' already exists", path);
        }
        if (st == GTT_OK) {
            st = gtt_file_stream_open(path, GTT_OPEN_WRITE_TRUNCATE, &file, err);
        }
        if (st == GTT_OK) {
            st = gtt_osw_extract(osw, e, file, err);
        }
        if (file != NULL) {
            gtt_status close_st = gtt_stream_flush(file);
            gtt_stream_close(file);
            if (st == GTT_OK) {
                st = close_st;
            }
        }
        if (st != GTT_OK) {
            gtt_remove_file(path, NULL);
            free(path);
            return st;
        }
        gtt_log(opts->log, opts->log_user, GTT_LOG_DEBUG, "wrote %s (%u bytes)",
                path, (unsigned)e->size);
        free(path);
    }
    return GTT_OK;
}
