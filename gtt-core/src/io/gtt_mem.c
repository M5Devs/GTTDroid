/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gtt/gtt_mem.h"

#include <stdlib.h>
#include <string.h>

#include "gtt_internal.h"

typedef struct mem_ctx {
    uint8_t *data; /* owned buffer (writable streams) */
    const uint8_t *view; /* read-only view */
    size_t size;
    size_t cap;
    size_t pos;
    int readonly;
} mem_ctx;

static gtt_status mem_read(void *ctx, void *buf, size_t len, size_t *out) {
    mem_ctx *m = (mem_ctx *)ctx;
    const uint8_t *src = m->readonly ? m->view : m->data;
    size_t avail = m->pos < m->size ? m->size - m->pos : 0;
    size_t n = len < avail ? len : avail;

    *out = 0;
    if (n > 0) {
        memcpy(buf, src + m->pos, n);
        m->pos += n;
        *out = n;
    }
    return GTT_OK;
}

static gtt_status mem_write(void *ctx, const void *buf, size_t len,
                            size_t *out) {
    mem_ctx *m = (mem_ctx *)ctx;
    size_t need;

    *out = 0;
    if (m->readonly) {
        return GTT_ERR_UNSUPPORTED;
    }
    if (len > SIZE_MAX - m->pos) {
        return GTT_ERR_OUT_OF_MEMORY;
    }
    need = m->pos + len;
    if (need > m->cap) {
        size_t cap = m->cap ? m->cap : 256;
        uint8_t *data;
        while (cap < need) {
            if (cap > SIZE_MAX / 2) {
                cap = need;
                break;
            }
            cap *= 2;
        }
        data = (uint8_t *)realloc(m->data, cap);
        if (data == NULL) {
            return GTT_ERR_OUT_OF_MEMORY;
        }
        m->data = data;
        m->cap = cap;
    }
    if (len > 0) {
        memcpy(m->data + m->pos, buf, len);
    }
    m->pos = need;
    if (need > m->size) {
        m->size = need;
    }
    *out = len;
    return GTT_OK;
}

static gtt_status mem_seek(void *ctx, int64_t offset, int whence) {
    mem_ctx *m = (mem_ctx *)ctx;
    int64_t base = 0;
    int64_t target;

    if (whence == GTT_SEEK_CUR) {
        base = (int64_t)m->pos;
    } else if (whence == GTT_SEEK_END) {
        base = (int64_t)m->size;
    }
    if (offset < 0 && base + offset < 0) {
        return GTT_ERR_RANGE;
    }
    target = base + offset;
    if (target < 0) {
        return GTT_ERR_RANGE;
    }
    m->pos = (size_t)target;
    return GTT_OK;
}

static gtt_status mem_tell(void *ctx, int64_t *out_pos) {
    mem_ctx *m = (mem_ctx *)ctx;
    *out_pos = (int64_t)m->pos;
    return GTT_OK;
}

static gtt_status mem_size(void *ctx, int64_t *out_size) {
    mem_ctx *m = (mem_ctx *)ctx;
    *out_size = (int64_t)m->size;
    return GTT_OK;
}

static gtt_status mem_set_size(void *ctx, int64_t size) {
    mem_ctx *m = (mem_ctx *)ctx;
    if (m->readonly || size < 0) {
        return GTT_ERR_UNSUPPORTED;
    }
    if ((uint64_t)size > m->cap) {
        uint8_t *data = (uint8_t *)realloc(m->data, (size_t)size);
        if (data == NULL) {
            return GTT_ERR_OUT_OF_MEMORY;
        }
        m->data = data;
        m->cap = (size_t)size;
    }
    if ((size_t)size > m->size) {
        memset(m->data + m->size, 0, (size_t)size - m->size);
    }
    m->size = (size_t)size;
    if (m->pos > m->size) {
        m->pos = m->size;
    }
    return GTT_OK;
}

static void mem_close(gtt_stream *stream) {
    mem_ctx *m = (mem_ctx *)stream->ctx;
    if (m != NULL) {
        if (!m->readonly) {
            free(m->data);
        }
        free(m);
    }
    free(stream);
}

static const gtt_stream_ops k_mem_ops = {
    mem_read, mem_write, mem_seek, mem_tell,
    mem_size, mem_set_size, NULL, mem_close,
};

static gtt_status mem_alloc(const void *data, size_t size, int readonly,
                            gtt_stream **out, gtt_error *err) {
    mem_ctx *m;
    gtt_stream *s;

    if (out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1, "null output");
    }
    *out = NULL;
    m = (mem_ctx *)calloc(1, sizeof(*m));
    if (m == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    m->readonly = readonly;
    m->view = (const uint8_t *)data;
    m->size = readonly ? size : 0;
    s = (gtt_stream *)calloc(1, sizeof(*s));
    if (s == NULL) {
        free(m);
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    s->ops = &k_mem_ops;
    s->ctx = m;
    *out = s;
    return GTT_OK;
}

gtt_status gtt_mem_stream_new(gtt_stream **out, gtt_error *err) {
    return mem_alloc(NULL, 0, 0, out, err);
}

gtt_status gtt_mem_stream_from(const void *data, size_t size, gtt_stream **out,
                               gtt_error *err) {
    if (data == NULL && size != 0) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1, "null buffer");
    }
    return mem_alloc(data, size, 1, out, err);
}

const uint8_t *gtt_mem_stream_data(const gtt_stream *s, size_t *out_size) {
    const mem_ctx *m;
    if (s == NULL || s->ctx == NULL) {
        return NULL;
    }
    m = (const mem_ctx *)s->ctx;
    if (out_size != NULL) {
        *out_size = m->size;
    }
    return m->readonly ? m->view : m->data;
}
