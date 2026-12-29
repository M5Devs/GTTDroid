/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_IO_H
#define GTT_IO_H

#include <stddef.h>
#include <stdint.h>

#include "gtt/gtt.h"
#include "gtt/gtt_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * A minimal seekable stream. gtt-core never opens files by itself; callers
 * provide the implementation. The Android app plugs SAF / Shizuku file
 * descriptors in here, the CLI and tests use gtt_file_stream (see gtt_file.h).
 *
 * Contract:
 *  - read/write return GTT_OK with *out_* set to the byte count; a short count
 *    is not an error (EOF on read, partial write on write).
 *  - seek/tell/size/set_size use absolute byte offsets.
 *  - size may return GTT_ERR_UNSUPPORTED for pipes; the container parsers
 *    require it for the archive itself.
 *  - set_size may be NULL; callers fall back to leaving trailing bytes.
 *  - close receives the handle and must release the implementation state *and*
 *    the gtt_stream object itself (see gtt_stream_close).
 */
typedef struct gtt_stream gtt_stream;

typedef struct gtt_stream_ops {
    gtt_status (*read)(void *ctx, void *buf, size_t len, size_t *out_read);
    gtt_status (*write)(void *ctx, const void *buf, size_t len, size_t *out_written);
    gtt_status (*seek)(void *ctx, int64_t offset, int whence);
    gtt_status (*tell)(void *ctx, int64_t *out_pos);
    gtt_status (*size)(void *ctx, int64_t *out_size);
    gtt_status (*set_size)(void *ctx, int64_t size);
    gtt_status (*flush)(void *ctx);
    void (*close)(gtt_stream *stream);
} gtt_stream_ops;

struct gtt_stream {
    const gtt_stream_ops *ops;
    void *ctx;
};

enum {
    GTT_SEEK_SET = 0,
    GTT_SEEK_CUR = 1,
    GTT_SEEK_END = 2
};

gtt_status gtt_stream_read(gtt_stream *s, void *buf, size_t len, size_t *out_read);
gtt_status gtt_stream_write(gtt_stream *s, const void *buf, size_t len,
                            size_t *out_written);
gtt_status gtt_stream_seek(gtt_stream *s, int64_t offset, int whence);
gtt_status gtt_stream_tell(gtt_stream *s, int64_t *out_pos);
gtt_status gtt_stream_size(gtt_stream *s, int64_t *out_size);
gtt_status gtt_stream_set_size(gtt_stream *s, int64_t size);
gtt_status gtt_stream_flush(gtt_stream *s);

/*
 * Releases the stream: the implementation's close() frees its own state and
 * the gtt_stream allocation. The pointer must not be used afterwards.
 */
void gtt_stream_close(gtt_stream *s);

/* Reads exactly len bytes or fails with GTT_ERR_TRUNCATED. */
gtt_status gtt_stream_read_exact(gtt_stream *s, void *buf, size_t len,
                                 gtt_error *err);

/* Writes exactly len bytes or fails with GTT_ERR_IO. */
gtt_status gtt_stream_write_all(gtt_stream *s, const void *buf, size_t len,
                                gtt_error *err);

/*
 * Copies exactly len bytes from src to dst through buf (buf_size bytes,
 * typically GTT_DEFAULT_BUFFER_SIZE). When out_crc is not NULL it receives the
 * CRC-32 of the copied bytes, so callers never need a second pass.
 */
gtt_status gtt_stream_copy(gtt_stream *src, gtt_stream *dst, uint64_t len,
                           uint8_t *buf, size_t buf_size, uint32_t *out_crc,
                           gtt_error *err);

#ifdef __cplusplus
}
#endif

#endif /* GTT_IO_H */
