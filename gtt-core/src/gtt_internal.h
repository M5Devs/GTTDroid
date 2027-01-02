/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_INTERNAL_H
#define GTT_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

/* Little-endian field access on raw bytes (ZIP is little-endian). */
static inline uint16_t gtt_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static inline uint32_t gtt_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static inline uint64_t gtt_le64(const uint8_t *p) {
    return (uint64_t)gtt_le32(p) | ((uint64_t)gtt_le32(p + 4) << 32);
}

static inline void gtt_put_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static inline void gtt_put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static inline void gtt_put_le64(uint8_t *p, uint64_t v) {
    gtt_put_le32(p, (uint32_t)(v & 0xFFFFFFFFu));
    gtt_put_le32(p + 4, (uint32_t)(v >> 32));
}

/* Growable byte buffer, used for Central Directory rebuilding. */
typedef struct gtt_buf {
    uint8_t *data;
    size_t size;
    size_t cap;
} gtt_buf;

void gtt_buf_init(gtt_buf *buf);
void gtt_buf_free(gtt_buf *buf);
gtt_status gtt_buf_reserve(gtt_buf *buf, size_t extra);
gtt_status gtt_buf_append(gtt_buf *buf, const void *data, size_t len);
gtt_status gtt_buf_append_u16(gtt_buf *buf, uint16_t v);
gtt_status gtt_buf_append_u32(gtt_buf *buf, uint32_t v);

/*
 * Entry-name policy shared by the ZIP and OSW readers: reject empty names,
 * absolute paths, "..", drive letters and backslashes. Names are compared
 * byte-wise, archives are case sensitive.
 */
int gtt_name_is_safe(const char *name, size_t len);

/* Reports through a gtt_log_fn when set. */
void gtt_log(gtt_log_fn fn, void *user, gtt_log_level level, const char *fmt,
             ...);

#endif /* GTT_INTERNAL_H */
