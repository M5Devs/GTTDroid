/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_ZIP_INTERNAL_H
#define GTT_ZIP_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"
#include "gtt/gtt_zip.h"

#define GTT_ZIP_SIG_LOCAL 0x04034b50u
#define GTT_ZIP_SIG_CENTRAL 0x02014b50u
#define GTT_ZIP_SIG_EOCD 0x06054b50u
#define GTT_ZIP_SIG_EOCD64 0x06064b50u
#define GTT_ZIP_SIG_EOCD64_LOCATOR 0x07064b50u

#define GTT_ZIP_EOCD_SIZE 22u
#define GTT_ZIP_EOCD64_SIZE 56u
#define GTT_ZIP_EOCD64_LOCATOR_SIZE 20u
#define GTT_ZIP_LOCAL_SIZE 30u
#define GTT_ZIP_CENTRAL_SIZE 46u
#define GTT_ZIP_MAX_COMMENT 65535u
#define GTT_ZIP_EXTRA_ZIP64 0x0001u

/* Public record plus the fields needed to rebuild the container. */
typedef struct zip_entry {
    gtt_zip_entry pub; /* must stay first: entry_at() exposes &pub */
    uint64_t cd_record_offset; /* absolute offset of the 46-byte record */
    uint16_t version_made;
    uint16_t version_needed;
    uint16_t internal_attr;
    uint8_t *extra; /* Central Directory extra field */
    uint16_t extra_len;
    uint8_t *comment; /* per-entry comment */
    uint16_t comment_len;
} zip_entry;

struct gtt_zip {
    gtt_stream *stream;
    int writable;
    int dirty;
    int64_t file_size;
    uint64_t base; /* bytes prepended to the archive (SFX stubs) */
    uint64_t cd_offset; /* absolute */
    uint64_t cd_size;
    uint64_t eocd_offset; /* absolute */
    uint64_t append_offset; /* absolute: where new local headers go */
    uint16_t disk_no;
    uint16_t cd_disk;
    /* ZIP64 record present: readable, but replace/compact stay ZIP32. */
    int zip64;
    uint32_t total_entries;
    uint8_t *comment;
    uint16_t comment_len;
    zip_entry *entries;
    size_t count;
    size_t cap;
};

gtt_status zip_read_at(gtt_zip *zip, uint64_t offset, void *buf, size_t len,
                       gtt_error *err);

/* Appends one Central Directory record for entry at new local offset. */
gtt_status zip_build_central(gtt_buf *buf, const zip_entry *e,
                             uint32_t local_offset, gtt_error *err);

gtt_status zip_write_all_at(gtt_zip *zip, uint64_t offset, const void *buf,
                            size_t len, gtt_error *err);

#endif /* GTT_ZIP_INTERNAL_H */
