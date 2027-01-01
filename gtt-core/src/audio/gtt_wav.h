/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_WAV_H
#define GTT_WAV_H

#include <stddef.h>
#include <stdint.h>

#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

#ifdef __cplusplus
extern "C" {
#endif

/* PCM payload of a RIFF/WAVE file, located without reading it. */
typedef struct gtt_wav_info {
    int format;   /* 1 = integer PCM, 3 = IEEE float, 0 when unsupported */
    int channels;
    int sample_rate;
    int bits;
    uint16_t block_align;
    uint64_t data_offset; /* absolute in the stream */
    uint64_t data_size;
} gtt_wav_info;

/*
 * Walks the RIFF chunks at [offset, offset + size) and fills `out`. Reads a few
 * hundred bytes, never the payload.
 */
gtt_status gtt_wav_scan(gtt_stream *in, uint64_t offset, uint64_t size,
                        gtt_wav_info *out, gtt_error *err);

/* Receives interleaved signed 16-bit PCM, `channels` samples per frame. */
typedef gtt_status (*gtt_pcm_sink)(void *user, const int16_t *pcm, int channels,
                                   size_t frames, gtt_error *err);

/*
 * Streams the data chunk through `sink` in whole frames. 8-bit unsigned, 16,
 * 24 and 32-bit integer and 32-bit float samples are all converted to int16.
 * `scratch` must hold at least one block; `buf_size` is the file read size.
 */
gtt_status gtt_wav_decode(gtt_stream *in, const gtt_wav_info *info,
                          gtt_pcm_sink sink, void *user, uint8_t *read_buf,
                          size_t read_size, int16_t *scratch,
                          size_t scratch_samples, uint64_t *out_frames,
                          gtt_error *err);

#ifdef __cplusplus
}
#endif

#endif /* GTT_WAV_H */
