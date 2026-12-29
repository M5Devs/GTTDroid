/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_DIR_H
#define GTT_DIR_H

#include <stddef.h>
#include <stdint.h>

#include "gtt/gtt_error.h"

typedef struct gtt_file_item {
    char *rel_path; /* "/"-separated, relative to the walk root */
    uint64_t size;
} gtt_file_item;

typedef struct gtt_file_list {
    gtt_file_item *items;
    size_t count;
    size_t cap;
} gtt_file_list;

void gtt_file_list_init(gtt_file_list *list);
void gtt_file_list_free(gtt_file_list *list);

/* Recursively collects regular files (symlinks are skipped). */
gtt_status gtt_dir_collect(const char *root, gtt_file_list *out, gtt_error *err);

/* Byte-wise sort by rel_path: the deterministic archive order. */
void gtt_file_list_sort(gtt_file_list *list);

#endif /* GTT_DIR_H */
