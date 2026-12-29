/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "window_stream.h"

#include <stdlib.h>

typedef struct window_ctx {
    gtt_stream *inner;
    int64_t base;
    int64_t size;
    int64_t pos;
} window_ctx;

static gtt_status window_read(void *ctx, void *buf, size_t len, size_t *out) {
    window_ctx *w = (window_ctx *)ctx;
    int64_t avail = w->size - w->pos;
    int64_t want;
    size_t got = 0;
    gtt_status st;

    *out = 0;
    if (avail <= 0) {
        return GTT_OK;
    }
    want = (int64_t)len < avail ? (int64_t)len : avail;
    st = gtt_stream_seek(w->inner, w->base + w->pos, GTT_SEEK_SET);
    if (st != GTT_OK) {
        return st;
    }
    st = gtt_stream_read(w->inner, buf, (size_t)want, &got);
    if (st != GTT_OK) {
        return st;
    }
    w->pos += (int64_t)got;
    *out = got;
    return GTT_OK;
}

static gtt_status window_write(void *ctx, const void *buf, size_t len,
                               size_t *out) {
    window_ctx *w = (window_ctx *)ctx;
    int64_t avail = w->size - w->pos;
    int64_t want;
    size_t put = 0;
    gtt_status st;

    *out = 0;
    if (avail <= 0) {
        return GTT_OK;
    }
    want = (int64_t)len < avail ? (int64_t)len : avail;
    st = gtt_stream_seek(w->inner, w->base + w->pos, GTT_SEEK_SET);
    if (st != GTT_OK) {
        return st;
    }
    st = gtt_stream_write(w->inner, buf, (size_t)want, &put);
    if (st != GTT_OK) {
        return st;
    }
    w->pos += (int64_t)put;
    *out = put;
    return GTT_OK;
}

static gtt_status window_seek(void *ctx, int64_t offset, int whence) {
    window_ctx *w = (window_ctx *)ctx;
    int64_t base = 0;
    int64_t target;

    if (whence == GTT_SEEK_CUR) {
        base = w->pos;
    } else if (whence == GTT_SEEK_END) {
        base = w->size;
    }
    target = base + offset;
    if (target < 0) {
        return GTT_ERR_RANGE;
    }
    w->pos = target;
    return GTT_OK;
}

static gtt_status window_tell(void *ctx, int64_t *out_pos) {
    window_ctx *w = (window_ctx *)ctx;
    *out_pos = w->pos;
    return GTT_OK;
}

static gtt_status window_size(void *ctx, int64_t *out_size) {
    window_ctx *w = (window_ctx *)ctx;
    *out_size = w->size;
    return GTT_OK;
}

static gtt_status window_flush(void *ctx) {
    window_ctx *w = (window_ctx *)ctx;
    return gtt_stream_flush(w->inner);
}

static void window_close(gtt_stream *stream) {
    window_ctx *w = (window_ctx *)stream->ctx;
    if (w != NULL) {
        gtt_stream_close(w->inner);
        free(w);
    }
    free(stream);
}

static const gtt_stream_ops k_window_ops = {
    window_read, window_write, window_seek, window_tell,
    window_size, NULL,         window_flush, window_close,
};

gtt_status window_stream_new(gtt_stream *inner, int64_t offset, int64_t size,
                             gtt_stream **out, gtt_error *err) {
    window_ctx *w;
    gtt_stream *s;

    if (inner == NULL || out == NULL || offset < 0 || size < 0) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid window stream arguments");
    }
    *out = NULL;
    w = (window_ctx *)calloc(1, sizeof(*w));
    s = (gtt_stream *)calloc(1, sizeof(*s));
    if (w == NULL || s == NULL) {
        free(w);
        free(s);
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    w->inner = inner;
    w->base = offset;
    w->size = size;
    s->ops = &k_window_ops;
    s->ctx = w;
    *out = s;
    return GTT_OK;
}
