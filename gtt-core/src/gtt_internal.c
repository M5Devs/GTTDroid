/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gtt_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gtt/gtt.h"

const char *gtt_version_string(void) { return GTT_VERSION_STRING; }

void gtt_buf_init(gtt_buf *buf) {
    buf->data = NULL;
    buf->size = 0;
    buf->cap = 0;
}

void gtt_buf_free(gtt_buf *buf) {
    free(buf->data);
    gtt_buf_init(buf);
}

gtt_status gtt_buf_reserve(gtt_buf *buf, size_t extra) {
    size_t need;
    size_t cap;
    uint8_t *data;

    if (extra > SIZE_MAX - buf->size) {
        return GTT_ERR_OUT_OF_MEMORY;
    }
    need = buf->size + extra;
    if (need <= buf->cap) {
        return GTT_OK;
    }
    cap = buf->cap ? buf->cap : 256;
    while (cap < need) {
        if (cap > SIZE_MAX / 2) {
            cap = need;
            break;
        }
        cap *= 2;
    }
    data = (uint8_t *)realloc(buf->data, cap);
    if (data == NULL) {
        return GTT_ERR_OUT_OF_MEMORY;
    }
    buf->data = data;
    buf->cap = cap;
    return GTT_OK;
}

gtt_status gtt_buf_append(gtt_buf *buf, const void *data, size_t len) {
    gtt_status st = gtt_buf_reserve(buf, len);
    if (st != GTT_OK) {
        return st;
    }
    if (len > 0) {
        memcpy(buf->data + buf->size, data, len);
    }
    buf->size += len;
    return GTT_OK;
}

gtt_status gtt_buf_append_u16(gtt_buf *buf, uint16_t v) {
    uint8_t tmp[2];
    gtt_put_le16(tmp, v);
    return gtt_buf_append(buf, tmp, sizeof(tmp));
}

gtt_status gtt_buf_append_u32(gtt_buf *buf, uint32_t v) {
    uint8_t tmp[4];
    gtt_put_le32(tmp, v);
    return gtt_buf_append(buf, tmp, sizeof(tmp));
}

static int component_ok(const char *p, size_t len) {
    if (len == 0) {
        return 0; /* leading, trailing or doubled separator */
    }
    if (len == 1 && p[0] == '.') {
        return 0;
    }
    if (len == 2 && p[0] == '.' && p[1] == '.') {
        return 0;
    }
    return 1;
}

int gtt_name_is_safe(const char *name, size_t len) {
    size_t i;
    size_t start = 0;

    if (name == NULL || len == 0) {
        return 0;
    }
    if (name[0] == '/' || name[0] == '\\') {
        return 0;
    }
    if (len >= 2 && name[1] == ':') {
        return 0; /* drive letter */
    }
    for (i = 0; i < len; i++) {
        if (name[i] == '/') {
            if (!component_ok(name + start, i - start)) {
                return 0;
            }
            start = i + 1;
        } else if (name[i] == '\\' || name[i] == '\0') {
            return 0;
        }
    }
    return component_ok(name + start, len - start);
}

void gtt_log(gtt_log_fn fn, void *user, gtt_log_level level, const char *fmt,
             ...) {
    char message[512];
    va_list ap;
    if (fn == NULL) {
        return;
    }
    va_start(ap, fmt);
    vsnprintf(message, sizeof(message), fmt, ap);
    va_end(ap);
    fn(user, level, message);
}
