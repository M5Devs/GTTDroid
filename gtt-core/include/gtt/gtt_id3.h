/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_ID3_H
#define GTT_ID3_H

#include <stddef.h>
#include <stdint.h>

#include "gtt/gtt.h"
#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * ID3 tag handling for MP3 payloads that end up inside a .osw.
 *
 * The game expects bare MPEG frames, so a leading ID3v2 tag makes it skip the
 * track. Both tags are stripped by seeking, never by loading the file: the
 * audio range is described here and copied with a fixed caller buffer.
 */

typedef struct gtt_id3_range {
    uint64_t audio_offset;    /* first byte of MPEG audio */
    uint64_t audio_size;      /* bytes of MPEG audio after both tags */
    uint32_t leading_bytes;   /* ID3v2 header + body (+ footer) removed */
    uint32_t trailing_bytes;  /* ID3v1 / TAG+ removed */
    int has_v2;               /* a well formed ID3v2 tag was found */
    int has_v1;               /* a 128 byte ID3v1 trailer was found */
    uint32_t tags_seen;       /* leading ID3v2 tags skipped (stacked tags) */
} gtt_id3_range;

/*
 * Locates the audio payload inside [0, file_size). Returns GTT_ERR_FORMAT when
 * an ID3v2 tag is present but malformed (bad synchsafe size, size beyond the
 * file) or when nothing but tags is left. Files without tags yield
 * audio_offset 0 and audio_size == file_size.
 */
gtt_status gtt_id3_scan(gtt_stream *in, uint64_t file_size, gtt_id3_range *out,
                        gtt_error *err);

/* Streams the audio range described by [range] from in to out. */
gtt_status gtt_id3_copy_audio(gtt_stream *in, gtt_stream *out,
                              const gtt_id3_range *range, uint8_t *buf,
                              size_t buf_size, gtt_error *err);

#ifdef __cplusplus
}
#endif

#endif /* GTT_ID3_H */
