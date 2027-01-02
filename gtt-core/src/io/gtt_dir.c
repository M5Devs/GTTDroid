/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gtt_dir.h"

#include <stdlib.h>
#include <string.h>

#include "gtt_internal.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#endif

#define GTT_DIR_MAX_DEPTH 32

void gtt_file_list_init(gtt_file_list *list) {
    list->items = NULL;
    list->count = 0;
    list->cap = 0;
}

void gtt_file_list_free(gtt_file_list *list) {
    size_t i;
    if (list == NULL) {
        return;
    }
    for (i = 0; i < list->count; i++) {
        free(list->items[i].rel_path);
    }
    free(list->items);
    gtt_file_list_init(list);
}

static gtt_status list_push(gtt_file_list *list, const char *rel,
                            uint64_t size) {
    gtt_file_item *item;
    char *copy;

    if (list->count == list->cap) {
        size_t cap = list->cap ? list->cap * 2 : 32;
        gtt_file_item *items =
            (gtt_file_item *)realloc(list->items, cap * sizeof(*items));
        if (items == NULL) {
            return GTT_ERR_OUT_OF_MEMORY;
        }
        list->items = items;
        list->cap = cap;
    }
    copy = (char *)malloc(strlen(rel) + 1);
    if (copy == NULL) {
        return GTT_ERR_OUT_OF_MEMORY;
    }
    strcpy(copy, rel);
    item = &list->items[list->count++];
    item->rel_path = copy;
    item->size = size;
    return GTT_OK;
}

static char *join_path(const char *dir, const char *name) {
    size_t dl = strlen(dir);
    size_t nl = strlen(name);
    int needs_sep = dl > 0 && dir[dl - 1] != '/' && dir[dl - 1] != '\\';
    char *out = (char *)malloc(dl + (size_t)needs_sep + nl + 1);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, dir, dl);
    if (needs_sep) {
        out[dl++] = '/';
    }
    memcpy(out + dl, name, nl + 1);
    return out;
}

static gtt_status walk(const char *dir, const char *rel_prefix, int depth,
                       gtt_file_list *out, gtt_error *err) {
#if defined(_WIN32)
    WIN32_FIND_DATAA fd;
    HANDLE h;
    char *pattern = join_path(dir, "*");
    gtt_status st = GTT_OK;

    if (pattern == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    h = FindFirstFileA(pattern, &fd);
    free(pattern);
    if (h == INVALID_HANDLE_VALUE) {
        return gtt_error_set(err, GTT_ERR_IO, -1, "cannot open directory '%s'",
                             dir);
    }
    do {
        char *full;
        char *rel;
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) {
            continue;
        }
        full = join_path(dir, fd.cFileName);
        if (full == NULL) {
            st = gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
            break;
        }
        if (rel_prefix[0] != '\0') {
            rel = join_path(rel_prefix, fd.cFileName);
        } else {
            rel = join_path("", fd.cFileName);
        }
        if (rel == NULL) {
            free(full);
            st = gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
            break;
        }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth >= GTT_DIR_MAX_DEPTH) {
                st = gtt_error_set(err, GTT_ERR_UNSUPPORTED, -1,
                                   "directory nesting too deep at '%s'", full);
            } else {
                st = walk(full, rel, depth + 1, out, err);
            }
        } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            /* skip symlinks / junctions */
        } else {
            uint64_t size = ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            st = list_push(out, rel, size);
        }
        free(full);
        free(rel);
        if (st != GTT_OK) {
            break;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return st;
#else
    DIR *d = opendir(dir);
    struct dirent *ent;
    gtt_status st = GTT_OK;

    if (d == NULL) {
        return gtt_error_set(err, GTT_ERR_IO, -1, "cannot open directory '%s'",
                             dir);
    }
    while ((ent = readdir(d)) != NULL) {
        struct stat sb;
        char *full;
        char *rel;

        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        full = join_path(dir, ent->d_name);
        if (full == NULL) {
            st = gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
            break;
        }
        if (lstat(full, &sb) != 0) {
            free(full);
            continue;
        }
        if (S_ISLNK(sb.st_mode)) {
            /* Follow links to files (a picked folder may be a link farm, and
             * the app stages a selection that way), never into directories:
             * that is how a scan turns into an infinite loop. */
            if (stat(full, &sb) != 0 || S_ISDIR(sb.st_mode)) {
                free(full);
                continue;
            }
        }
        rel = rel_prefix[0] != '\0' ? join_path(rel_prefix, ent->d_name)
                                    : join_path("", ent->d_name);
        if (rel == NULL) {
            free(full);
            st = gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
            break;
        }
        if (S_ISDIR(sb.st_mode)) {
            if (depth >= GTT_DIR_MAX_DEPTH) {
                st = gtt_error_set(err, GTT_ERR_UNSUPPORTED, -1,
                                   "directory nesting too deep at '%s'", full);
            } else {
                st = walk(full, rel, depth + 1, out, err);
            }
        } else if (S_ISREG(sb.st_mode)) {
            st = list_push(out, rel, (uint64_t)sb.st_size);
        }
        free(full);
        free(rel);
        if (st != GTT_OK) {
            break;
        }
    }
    closedir(d);
    return st;
#endif
}

gtt_status gtt_dir_collect(const char *root, gtt_file_list *out, gtt_error *err) {
    if (root == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid directory arguments");
    }
    return walk(root, "", 0, out, err);
}

static int compare_items(const void *a, const void *b) {
    const gtt_file_item *ia = (const gtt_file_item *)a;
    const gtt_file_item *ib = (const gtt_file_item *)b;
    return strcmp(ia->rel_path, ib->rel_path);
}

void gtt_file_list_sort(gtt_file_list *list) {
    if (list != NULL && list->count > 1) {
        qsort(list->items, list->count, sizeof(list->items[0]), compare_items);
    }
}
