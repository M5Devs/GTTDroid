/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_ZIP_H
#define GTT_ZIP_H

#include <stddef.h>
#include <stdint.h>

#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GTT_ZIP_METHOD_STORE 0u
#define GTT_ZIP_METHOD_DEFLATE 8u

#define GTT_ZIP_FLAG_ENCRYPTED 0x0001u
#define GTT_ZIP_FLAG_DATA_DESCRIPTOR 0x0008u

typedef struct gtt_zip gtt_zip;

/*
 * One Central Directory record. name is NUL-terminated and owned by the
 * gtt_zip handle; the pointer stays valid until gtt_zip_close(). The struct is
 * a snapshot: re-read it after a successful gtt_zip_replace().
 */
typedef struct gtt_zip_entry {
    const char *name;
    uint32_t crc32;
    uint64_t compressed_size;
    uint64_t uncompressed_size;
    uint64_t header_offset; /* Local File Header, absolute offset */
    uint64_t data_offset;   /* payload, absolute offset */
    uint16_t method;
    uint16_t flags;
    uint16_t mod_time;
    uint16_t mod_date;
    uint32_t external_attr;
} gtt_zip_entry;

/*
 * Opens a ZIP archive. The stream must be seekable and readable; when writable
 * is non-zero, replace operations may modify it in place.
 *
 * Both the classic ZIP32 layout and the ZIP64 end record are read, so APKs and
 * OBBs of any size open; ZIP64 archives are read-only here (replace/compact
 * return GTT_ERR_ZIP64). Multi-disk archives return GTT_ERR_MULTI_DISK.
 * Encrypted and deflated entries are listed normally; gtt_zip_extract() writes
 * both, only in-place replace refuses them (GTT_ERR_ENCRYPTED /
 * GTT_ERR_COMPRESSED).
 */
gtt_status gtt_zip_open(gtt_stream *stream, int writable, gtt_zip **out,
                        gtt_error *err);
void gtt_zip_close(gtt_zip *zip);

size_t gtt_zip_count(const gtt_zip *zip);
const gtt_zip_entry *gtt_zip_entry_at(const gtt_zip *zip, size_t index);
const gtt_zip_entry *gtt_zip_find(const gtt_zip *zip, const char *name);

/*
 * Locates a station archive inside an OBB without assuming one exact path.
 * Matching is case-insensitive and separator-agnostic ('\\' == '/'), and
 * tries, in order:
 *   1. "<anything>/audio/streams/<code>.<ext>"   (retail layout)
 *   2. "<anything>/streams/<code>.<ext>"
 *   3. "<code>.<ext>" at the archive root        (modded / repacked OBBs)
 * extension defaults to "osw" when NULL or empty; pass "osw.idx" to locate
 * the companion index. Returns NULL when nothing
 * matches, so callers can fall back to gtt_zip_collect_stream_samples().
 */
const gtt_zip_entry *gtt_zip_find_station(const gtt_zip *zip, const char *code,
                                          const char *extension);

/*
 * Copies up to cap entry names that look like station audio: first every
 * ".osw" (any case), then entries below a "streams" directory. The pointers
 * stay owned by the gtt_zip handle. Returns how many were written; use it to
 * show "the OBB really contains these files" when a lookup fails.
 */
size_t gtt_zip_collect_stream_samples(const gtt_zip *zip, const char **out,
                                      size_t cap);

/* Non-zero when the archive was read through a ZIP64 end record. */
int gtt_zip_is_zip64(const gtt_zip *zip);

/* Non-zero once the archive on the stream differs from the one on disk. */
int gtt_zip_is_dirty(const gtt_zip *zip);

/*
 * Replaces the content of an existing STORE entry without extracting the
 * archive:
 *   - size <= old size: overwrite in place, rewrite the Local File Header and
 *     the Central Directory record; the archive length is unchanged.
 *   - size >  old size: append header + payload at the old Central Directory
 *     offset, then write a fresh Central Directory and EOCD.
 * data must be seekable and is consumed from its current position.
 * size must equal the number of bytes available from that position.
 *
 * Growing an archive needs a stream that can be truncated (set_size); if it
 * cannot, the stale EOCD signature is erased instead so a later open still
 * finds the new record. A crash during a write can leave the archive damaged:
 * use gtt_zip_compact() when crash safety matters.
 */
gtt_status gtt_zip_replace(gtt_zip *zip, const char *name, gtt_stream *data,
                           int64_t size, gtt_error *err);

/* Convenience wrapper over gtt_zip_replace for small in-memory payloads. */
gtt_status gtt_zip_replace_bytes(gtt_zip *zip, const char *name,
                                 const void *data, size_t size, gtt_error *err);

/*
 * Streams one entry out and verifies its CRC-32. STORE payloads are copied,
 * DEFLATE payloads are inflated through a fixed 64 KiB window, so memory stays
 * flat no matter how large the entry or the archive is.
 */
gtt_status gtt_zip_extract(gtt_zip *zip, const char *name, gtt_stream *out,
                           gtt_error *err);

/*
 * Writes a rebuilt archive to out: entries keep their Central Directory order,
 * dead space from previous in-place replacements is dropped. Every method is
 * copied verbatim, so this also works for deflated archives.
 *
 * out must be an empty, writable stream distinct from the archive stream; it
 * is truncated to the rebuilt length when the stream supports set_size. The
 * source archive is never modified.
 */
gtt_status gtt_zip_compact(gtt_zip *zip, gtt_stream *out, gtt_error *err);

#ifdef __cplusplus
}
#endif

#endif /* GTT_ZIP_H */
