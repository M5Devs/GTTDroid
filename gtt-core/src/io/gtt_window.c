/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Byte-range window over a gtt_stream. See gtt_window.h.
 */

#include "gtt/gtt_window.h"

#include <stdlib.h>

#include "gtt/gtt_io.h"

typedef struct window_ctx {
    gtt_stream *base;
    uint64_t offset;
    uint64_t length;
    uint64_t pos;
} window_ctx;

static gtt_status window_read(void *ctx, void *buf, size_t len, size_t *out) {
    window_ctx *w = (window_ctx *)ctx;
    size_t want = len;
    gtt_status st;

    *out = 0;
    if (w->pos >= w->length) {
        return GTT_OK;
    }
    if ((uint64_t)want > w->length - w->pos) {
        want = (size_t)(w->length - w->pos);
    }
    st = gtt_stream_seek(w->base, (int64_t)(w->offset + w->pos), GTT_SEEK_SET);
    if (st != GTT_OK) {
        return st;
    }
    st = gtt_stream_read(w->base, buf, want, out);
    if (st == GTT_OK) {
        w->pos += *out;
    }
    return st;
}

static gtt_status window_seek(void *ctx, int64_t offset, int whence) {
    window_ctx *w = (window_ctx *)ctx;
    int64_t base = 0;
    int64_t target;

    if (whence == GTT_SEEK_CUR) {
        base = (int64_t)w->pos;
    } else if (whence == GTT_SEEK_END) {
        base = (int64_t)w->length;
    } else if (whence != GTT_SEEK_SET) {
        return GTT_ERR_INVALID_ARGUMENT;
    }
    target = base + offset;
    if (target < 0) {
        return GTT_ERR_RANGE;
    }
    /* Seeking past the end is allowed; reads then return EOF, like a file. */
    w->pos = (uint64_t)target;
    return GTT_OK;
}

static gtt_status window_tell(void *ctx, int64_t *out) {
    *out = (int64_t)((window_ctx *)ctx)->pos;
    return GTT_OK;
}

static gtt_status window_size(void *ctx, int64_t *out) {
    *out = (int64_t)((window_ctx *)ctx)->length;
    return GTT_OK;
}

static gtt_status window_flush(void *ctx) {
    (void)ctx;
    return GTT_OK;
}

static void window_close(gtt_stream *stream) {
    free(stream->ctx);
    free(stream);
}

static const gtt_stream_ops k_window_ops = {
    window_read, NULL /* write */, window_seek, window_tell,
    window_size, NULL /* set_size */, window_flush, window_close,
};

gtt_status gtt_stream_window_open(gtt_stream *base, uint64_t offset,
                                  uint64_t length, gtt_stream **out,
                                  gtt_error *err) {
    window_ctx *ctx;
    gtt_stream *stream;
    int64_t base_size = 0;
    gtt_status st;

    if (out != NULL) {
        *out = NULL;
    }
    if (base == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid window arguments");
    }
    st = gtt_stream_size(base, &base_size);
    if (st != GTT_OK) {
        return gtt_error_set(err, st, -1,
                             "the underlying stream has no known size");
    }
    if (offset > (uint64_t)base_size ||
        length > (uint64_t)base_size - offset) {
        return gtt_error_set(err, GTT_ERR_RANGE, (int64_t)offset,
                             "window %llu+%llu is outside the %lld byte stream",
                             (unsigned long long)offset,
                             (unsigned long long)length, (long long)base_size);
    }

    ctx = (window_ctx *)calloc(1, sizeof(*ctx));
    stream = (gtt_stream *)calloc(1, sizeof(*stream));
    if (ctx == NULL || stream == NULL) {
        free(ctx);
        free(stream);
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    ctx->base = base;
    ctx->offset = offset;
    ctx->length = length;
    stream->ops = &k_window_ops;
    stream->ctx = ctx;
    *out = stream;
    return GTT_OK;
}
