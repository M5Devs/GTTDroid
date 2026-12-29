/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gtt/gtt_io.h"

#include <string.h>

#include "gtt/gtt_crc32.h"
#include "gtt_internal.h"

gtt_status gtt_stream_read(gtt_stream *s, void *buf, size_t len,
                           size_t *out_read) {
    size_t local = 0;
    if (out_read == NULL) {
        out_read = &local;
    }
    *out_read = 0;
    if (s == NULL || s->ops == NULL || s->ops->read == NULL) {
        return GTT_ERR_INVALID_ARGUMENT;
    }
    return s->ops->read(s->ctx, buf, len, out_read);
}

gtt_status gtt_stream_write(gtt_stream *s, const void *buf, size_t len,
                            size_t *out_written) {
    size_t local = 0;
    if (out_written == NULL) {
        out_written = &local;
    }
    *out_written = 0;
    if (s == NULL || s->ops == NULL || s->ops->write == NULL) {
        return GTT_ERR_INVALID_ARGUMENT;
    }
    return s->ops->write(s->ctx, buf, len, out_written);
}

gtt_status gtt_stream_seek(gtt_stream *s, int64_t offset, int whence) {
    if (s == NULL || s->ops == NULL || s->ops->seek == NULL) {
        return GTT_ERR_INVALID_ARGUMENT;
    }
    return s->ops->seek(s->ctx, offset, whence);
}

gtt_status gtt_stream_tell(gtt_stream *s, int64_t *out_pos) {
    if (s == NULL || s->ops == NULL || s->ops->tell == NULL ||
        out_pos == NULL) {
        return GTT_ERR_INVALID_ARGUMENT;
    }
    return s->ops->tell(s->ctx, out_pos);
}

gtt_status gtt_stream_size(gtt_stream *s, int64_t *out_size) {
    if (s == NULL || s->ops == NULL || s->ops->size == NULL ||
        out_size == NULL) {
        return GTT_ERR_INVALID_ARGUMENT;
    }
    return s->ops->size(s->ctx, out_size);
}

gtt_status gtt_stream_set_size(gtt_stream *s, int64_t size) {
    if (s == NULL || s->ops == NULL || s->ops->set_size == NULL) {
        return GTT_ERR_UNSUPPORTED;
    }
    return s->ops->set_size(s->ctx, size);
}

gtt_status gtt_stream_flush(gtt_stream *s) {
    if (s == NULL || s->ops == NULL || s->ops->flush == NULL) {
        return GTT_OK;
    }
    return s->ops->flush(s->ctx);
}

void gtt_stream_close(gtt_stream *s) {
    if (s == NULL) {
        return;
    }
    if (s->ops != NULL && s->ops->close != NULL) {
        s->ops->close(s);
    }
}

gtt_status gtt_stream_read_exact(gtt_stream *s, void *buf, size_t len,
                                 gtt_error *err) {
    size_t done = 0;
    while (done < len) {
        size_t got = 0;
        gtt_status st = gtt_stream_read(s, (uint8_t *)buf + done, len - done,
                                        &got);
        if (st != GTT_OK) {
            return gtt_error_set(err, st, -1, "read failed after %lu bytes",
                                 (unsigned long)done);
        }
        if (got == 0) {
            return gtt_error_set(err, GTT_ERR_TRUNCATED, -1,
                                 "unexpected end of stream (%lu of %lu bytes)",
                                 (unsigned long)done, (unsigned long)len);
        }
        done += got;
    }
    return GTT_OK;
}

gtt_status gtt_stream_write_all(gtt_stream *s, const void *buf, size_t len,
                                gtt_error *err) {
    size_t done = 0;
    while (done < len) {
        size_t put = 0;
        gtt_status st = gtt_stream_write(s, (const uint8_t *)buf + done,
                                         len - done, &put);
        if (st != GTT_OK) {
            return gtt_error_set(err, st, -1, "write failed after %lu bytes",
                                 (unsigned long)done);
        }
        if (put == 0) {
            return gtt_error_set(err, GTT_ERR_IO, -1,
                                 "stream accepted 0 of %lu bytes",
                                 (unsigned long)(len - done));
        }
        done += put;
    }
    return GTT_OK;
}

gtt_status gtt_stream_copy(gtt_stream *src, gtt_stream *dst, uint64_t len,
                           uint8_t *buf, size_t buf_size, uint32_t *out_crc,
                           gtt_error *err) {
    uint32_t crc = GTT_CRC32_INIT;

    if (src == NULL || dst == NULL || buf == NULL || buf_size == 0) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid copy arguments");
    }
    while (len > 0) {
        size_t want = len < (uint64_t)buf_size ? (size_t)len : buf_size;
        size_t got = 0;
        gtt_status st = gtt_stream_read(src, buf, want, &got);
        if (st != GTT_OK) {
            return gtt_error_set(err, st, -1, "read failed while copying");
        }
        if (got == 0) {
            return gtt_error_set(err, GTT_ERR_TRUNCATED, -1,
                                 "source ended %llu bytes early",
                                 (unsigned long long)len);
        }
        st = gtt_stream_write_all(dst, buf, got, err);
        if (st != GTT_OK) {
            return st;
        }
        crc = gtt_crc32(crc, buf, got);
        len -= got;
    }
    if (out_crc != NULL) {
        *out_crc = crc;
    }
    return GTT_OK;
}
