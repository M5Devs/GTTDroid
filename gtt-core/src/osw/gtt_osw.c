/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * .osw + .osw.idx reader. The index is parsed record by record; nothing is
 * buffered beyond the entry table (names only). Both layouts are detected:
 * a STORE-ZIP .osw is opened through the ZIP reader, otherwise the offsets in
 * the .idx are used directly against the raw file.
 */

#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_crc32.h"
#include "gtt/gtt_osw.h"
#include "gtt/gtt_zip.h"
#include "gtt_internal.h"
#include "gtt_osw_internal.h"

struct gtt_osw {
    gtt_stream *osw;
    gtt_stream *idx;
    gtt_osw_layout layout;
    uint32_t declared_count;
    gtt_osw_entry *entries;
    size_t count;
    size_t cap;
    uint64_t osw_size;
    gtt_zip *zip; /* only for STORE_ZIP */
};

/* Reads up to len bytes; *got < len only at end of stream. */
static gtt_status read_up_to(gtt_stream *s, void *buf, size_t len,
                             size_t *got, gtt_error *err) {
    size_t done = 0;
    *got = 0;
    while (done < len) {
        size_t n = 0;
        gtt_status st = gtt_stream_read(s, (uint8_t *)buf + done, len - done,
                                        &n);
        if (st != GTT_OK) {
            return gtt_error_set(err, st, -1, "cannot read the index stream");
        }
        if (n == 0) {
            break;
        }
        done += n;
    }
    *got = done;
    return GTT_OK;
}

static gtt_status push_entry(gtt_osw *osw, char *name, uint64_t offset,
                             uint32_t size, gtt_error *err) {
    if (osw->count == osw->cap) {
        size_t cap = osw->cap ? osw->cap * 2 : 64;
        gtt_osw_entry *items =
            (gtt_osw_entry *)realloc(osw->entries, cap * sizeof(*items));
        if (items == NULL) {
            return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                                 "out of memory");
        }
        osw->entries = items;
        osw->cap = cap;
    }
    osw->entries[osw->count].name = name;
    osw->entries[osw->count].offset = offset;
    osw->entries[osw->count].size = size;
    osw->entries[osw->count].crc32 = 0;
    osw->entries[osw->count].has_crc = 0;
    osw->count++;
    return GTT_OK;
}

static gtt_status parse_index(gtt_osw *osw, gtt_error *err) {
    uint8_t count_raw[GTT_OSW_IDX_HEADER];
    size_t got = 0;
    gtt_status st;

    st = read_up_to(osw->idx, count_raw, sizeof(count_raw), &got, err);
    if (st != GTT_OK) {
        return st;
    }
    if (got != sizeof(count_raw)) {
        return gtt_error_set(err, GTT_ERR_TRUNCATED, 0,
                             "index is shorter than its 4-byte header");
    }
    osw->declared_count = gtt_le32(count_raw);

    for (;;) {
        uint8_t rec[GTT_OSW_IDX_RECORD];
        uint32_t offset;
        uint32_t size;
        uint16_t name_len;
        char *name;

        st = read_up_to(osw->idx, rec, sizeof(rec), &got, err);
        if (st != GTT_OK) {
            return st;
        }
        if (got == 0) {
            break;
        }
        if (got != sizeof(rec)) {
            return gtt_error_set(err, GTT_ERR_TRUNCATED, -1,
                                 "index entry header is truncated");
        }
        offset = gtt_le32(rec);
        size = gtt_le32(rec + 4);
        name_len = gtt_le16(rec + 8);
        if (name_len == 0 || name_len > GTT_OSW_NAME_MAX) {
            return gtt_error_set(err, GTT_ERR_NAME, -1,
                                 "invalid index name length %u",
                                 (unsigned)name_len);
        }
        name = (char *)malloc((size_t)name_len + 1);
        if (name == NULL) {
            return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                                 "out of memory");
        }
        st = read_up_to(osw->idx, name, name_len, &got, err);
        if (st != GTT_OK) {
            free(name);
            return st;
        }
        if (got != name_len) {
            free(name);
            return gtt_error_set(err, GTT_ERR_TRUNCATED, -1,
                                 "index entry name is truncated");
        }
        name[name_len] = '\0';
        if (!gtt_name_is_safe(name, name_len)) {
            gtt_status code =
                gtt_error_set(err, GTT_ERR_NAME, -1,
                              "unsafe entry name in index: '%s'", name);
            free(name);
            return code;
        }
        if ((uint64_t)offset + (uint64_t)size > osw->osw_size) {
            gtt_status code =
                gtt_error_set(err, GTT_ERR_RANGE, (int64_t)offset,
                              "entry '%s' lies outside the .osw", name);
            free(name);
            return code;
        }
        st = push_entry(osw, name, offset, size, err);
        if (st != GTT_OK) {
            free(name);
            return st;
        }
    }
    return GTT_OK;
}

static gtt_status detect_layout(gtt_osw *osw, gtt_error *err) {
    gtt_zip *zip = NULL;
    gtt_error tmp;
    gtt_status st;

    gtt_error_clear(&tmp);
    st = gtt_zip_open(osw->osw, 0, &zip, &tmp);
    if (st == GTT_OK) {
        size_t i;
        osw->zip = zip;
        osw->layout = GTT_OSW_LAYOUT_STORE_ZIP;
        for (i = 0; i < osw->count; i++) {
            const gtt_zip_entry *ze = gtt_zip_find(zip, osw->entries[i].name);
            if (ze == NULL) {
                continue;
            }
            osw->entries[i].offset = ze->data_offset;
            osw->entries[i].size = ze->compressed_size;
            osw->entries[i].crc32 = ze->crc32;
            osw->entries[i].has_crc = 1;
        }
        return GTT_OK;
    }
    if (st == GTT_ERR_ZIP64 || st == GTT_ERR_MULTI_DISK) {
        return gtt_error_set(err, st, -1,
                             "the .osw is a ZIP archive gtt-core cannot read");
    }
    osw->layout = GTT_OSW_LAYOUT_CONCATENATED;
    return GTT_OK;
}

gtt_status gtt_osw_open(gtt_stream *osw_stream, gtt_stream *idx,
                        gtt_osw **out, gtt_error *err) {
    gtt_osw *osw;
    int64_t size = 0;
    gtt_status st;

    if (osw_stream == NULL || idx == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid osw arguments");
    }
    if (osw_stream == idx) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "the .osw and .idx streams must differ");
    }
    *out = NULL;
    st = gtt_stream_size(osw_stream, &size);
    if (st != GTT_OK || size < 0) {
        return gtt_error_set(err, GTT_ERR_UNSUPPORTED, -1,
                             "the .osw stream must report its size");
    }
    osw = (gtt_osw *)calloc(1, sizeof(*osw));
    if (osw == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    osw->osw = osw_stream;
    osw->idx = idx;
    osw->osw_size = (uint64_t)size;
    osw->layout = GTT_OSW_LAYOUT_UNKNOWN;

    st = parse_index(osw, err);
    if (st == GTT_OK) {
        st = detect_layout(osw, err);
    }
    if (st != GTT_OK) {
        gtt_osw_close(osw);
        return st;
    }
    *out = osw;
    return GTT_OK;
}

/*
 * Opens a bare STORE-ZIP .osw (the vanilla files inside main.*.obb carry no
 * .osw.idx) and derives the entry table from the ZIP central directory.
 */
gtt_status gtt_osw_open_zip(gtt_stream *osw_stream, gtt_osw **out,
                            gtt_error *err) {
    gtt_osw *osw;
    gtt_zip *zip = NULL;
    int64_t size = 0;
    size_t i;
    gtt_status st;

    if (osw_stream == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid osw arguments");
    }
    *out = NULL;
    st = gtt_stream_size(osw_stream, &size);
    if (st != GTT_OK || size < 0) {
        return gtt_error_set(err, GTT_ERR_UNSUPPORTED, -1,
                             "the .osw stream must report its size");
    }
    st = gtt_zip_open(osw_stream, 0, &zip, err);
    if (st != GTT_OK) {
        return st;
    }
    osw = (gtt_osw *)calloc(1, sizeof(*osw));
    if (osw == NULL) {
        gtt_zip_close(zip);
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    osw->osw = osw_stream;
    osw->idx = NULL;
    osw->zip = zip;
    osw->layout = GTT_OSW_LAYOUT_STORE_ZIP;
    osw->osw_size = (uint64_t)size;

    for (i = 0; i < gtt_zip_count(zip); i++) {
        const gtt_zip_entry *ze = gtt_zip_entry_at(zip, i);
        char *name;
        size_t name_len;
        if (ze == NULL || ze->name == NULL) {
            continue;
        }
        name_len = strlen(ze->name);
        if (name_len == 0 || name_len > GTT_OSW_NAME_MAX) {
            gtt_osw_close(osw);
            return gtt_error_set(err, GTT_ERR_NAME, -1,
                                 "invalid entry name length %lu",
                                 (unsigned long)name_len);
        }
        name = (char *)malloc(name_len + 1);
        if (name == NULL) {
            gtt_osw_close(osw);
            return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                                 "out of memory");
        }
        memcpy(name, ze->name, name_len + 1);
        st = push_entry(osw, name, ze->data_offset, ze->compressed_size, err);
        if (st != GTT_OK) {
            free(name);
            gtt_osw_close(osw);
            return st;
        }
        osw->entries[osw->count - 1].crc32 = ze->crc32;
        osw->entries[osw->count - 1].has_crc = 1;
    }
    osw->declared_count = (uint32_t)osw->count;
    *out = osw;
    return GTT_OK;
}

void gtt_osw_close(gtt_osw *osw) {
    size_t i;
    if (osw == NULL) {
        return;
    }
    for (i = 0; i < osw->count; i++) {
        free((void *)osw->entries[i].name);
    }
    free(osw->entries);
    gtt_zip_close(osw->zip);
    free(osw);
}

gtt_osw_layout gtt_osw_layout_of(const gtt_osw *osw) {
    return osw != NULL ? osw->layout : GTT_OSW_LAYOUT_UNKNOWN;
}

uint32_t gtt_osw_declared_count(const gtt_osw *osw) {
    return osw != NULL ? osw->declared_count : 0;
}

size_t gtt_osw_count(const gtt_osw *osw) {
    return osw != NULL ? osw->count : 0;
}

const gtt_osw_entry *gtt_osw_entry_at(const gtt_osw *osw, size_t index) {
    if (osw == NULL || index >= osw->count) {
        return NULL;
    }
    return &osw->entries[index];
}

const gtt_osw_entry *gtt_osw_find(const gtt_osw *osw, const char *name) {
    size_t i;
    if (osw == NULL || name == NULL) {
        return NULL;
    }
    for (i = 0; i < osw->count; i++) {
        if (strcmp(osw->entries[i].name, name) == 0) {
            return &osw->entries[i];
        }
    }
    return NULL;
}

gtt_status gtt_osw_read_entry(gtt_osw *osw, const gtt_osw_entry *entry,
                              uint64_t offset, void *buf, size_t len,
                              size_t *out_read, gtt_error *err) {
    uint64_t skip;
    int64_t saved = 0;
    gtt_status st;

    if (out_read != NULL) {
        *out_read = 0;
    }
    if (osw == NULL || entry == NULL || buf == NULL || len == 0) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid read arguments");
    }
    if (offset >= entry->size) {
        return GTT_OK; /* nothing there: an empty read */
    }
    skip = entry->size - offset < len ? entry->size - offset : len;
    st = gtt_stream_tell(osw->osw, &saved);
    if (st != GTT_OK) {
        return st;
    }
    st = gtt_stream_seek(osw->osw, (int64_t)(entry->offset + offset),
                         GTT_SEEK_SET);
    if (st == GTT_OK) {
        st = gtt_stream_read(osw->osw, buf, (size_t)skip, out_read);
    }
    {
        gtt_status back = gtt_stream_seek(osw->osw, saved, GTT_SEEK_SET);
        if (st == GTT_OK) {
            st = back;
        }
    }
    if (st != GTT_OK) {
        return gtt_error_set(err, st, (int64_t)(entry->offset + offset),
                             "cannot read '%s'", entry->name);
    }
    return GTT_OK;
}

gtt_status gtt_osw_extract(gtt_osw *osw, const gtt_osw_entry *entry,
                           gtt_stream *out, gtt_error *err) {
    uint8_t *buf;
    uint32_t crc = 0;
    gtt_status st;

    if (osw == NULL || entry == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid extract arguments");
    }
    {
        size_t i;
        int owned = 0;
        for (i = 0; i < osw->count; i++) {
            if (entry == &osw->entries[i]) {
                owned = 1;
                break;
            }
        }
        if (!owned) {
            return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                                 "entry does not belong to this archive");
        }
    }
    if (osw->zip != NULL) {
        const gtt_zip_entry *ze = gtt_zip_find(osw->zip, entry->name);
        if (ze != NULL) {
            return gtt_zip_extract(osw->zip, entry->name, out, err);
        }
    }
    buf = (uint8_t *)malloc(GTT_DEFAULT_BUFFER_SIZE);
    if (buf == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    st = gtt_stream_seek(osw->osw, (int64_t)entry->offset, GTT_SEEK_SET);
    if (st == GTT_OK) {
        st = gtt_stream_copy(osw->osw, out, entry->size, buf,
                             GTT_DEFAULT_BUFFER_SIZE, &crc, err);
    }
    free(buf);
    if (st != GTT_OK) {
        return st;
    }
    if (entry->has_crc && crc != entry->crc32) {
        return gtt_error_set(err, GTT_ERR_CRC, (int64_t)entry->offset,
                             "CRC-32 mismatch for '%s' (stored %08X, got %08X)",
                             entry->name, (unsigned)entry->crc32,
                             (unsigned)crc);
    }
    return GTT_OK;
}
