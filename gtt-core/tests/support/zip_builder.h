/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_ZIP_BUILDER_H
#define GTT_ZIP_BUILDER_H

#include <stddef.h>
#include <stdint.h>

typedef struct zb_entry {
    const char *name;
    const unsigned char *data;
    size_t size;
    uint16_t method; /* 0 = STORE, 8 = "deflate" (payload is not real deflate) */
    uint16_t flags;
    int bad_crc; /* store CRC ^ 0xFFFFFFFF to simulate corruption */
} zb_entry;

/*
 * Writes a ZIP32 archive with the given entries (Central Directory order).
 * prefix/prefix_len bytes are written before the archive, emulating a
 * self-extracting stub. offsets, when not NULL, receives the absolute offset
 * of each entry's payload.
 */
int zb_write(const char *path, const zb_entry *entries, size_t count,
             const void *prefix, size_t prefix_len, uint64_t *offsets);

/* Total size a compacted archive with these entries should have. */
uint64_t zb_expected_compact_size(const zb_entry *entries, size_t count);

#endif /* GTT_ZIP_BUILDER_H */
