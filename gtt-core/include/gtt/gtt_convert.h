/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_CONVERT_H
#define GTT_CONVERT_H

#include <stddef.h>
#include <stdint.h>

#include "gtt/gtt.h"
#include "gtt/gtt_audio.h"
#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Slot-matched audio conversion for GTA: SA stations.
 *
 * A station slot plays its MP3 at the rate and channel count it was encoded
 * with. Feeding a 44.1 kHz stereo track into a 32 kHz mono slot makes the game
 * play it slow and pitched down, which is exactly what happened with a real
 * user track on a phone. This converter decodes the track with minimp3,
 * downmixes, resamples with a band-limited kernel and re-encodes CBR Layer III
 * with shine, streaming in fixed blocks: memory stays under GTT_CONVERT_
 * WORKSPACE_BYTES no matter how long the track is.
 *
 * When the input already matches the target (and its ID3 tags are stripped by
 * the caller) the payload is copied verbatim: lossless and instant.
 */

/* Mono, 32000 Hz: what the vanilla stations use, and the fallback when no
 * original .osw is available to be inspected. */
#define GTT_CONVERT_FALLBACK_RATE 32000
#define GTT_CONVERT_FALLBACK_CHANNELS 1

typedef struct gtt_convert_options {
    int target_sample_rate;  /* 0 -> GTT_CONVERT_FALLBACK_RATE */
    int target_channels;     /* 0 -> GTT_CONVERT_FALLBACK_CHANNELS */
    int bitrate_kbps;        /* 0 -> 96 mono / 128 stereo at the target rate */
    int quality;             /* -1 -> encoder default (1: with the model) */
    uint32_t buffer_size;    /* 0 -> GTT_DEFAULT_BUFFER_SIZE (64 KiB) */
    gtt_log_fn log;
    void *log_user;
} gtt_convert_options;

void gtt_convert_options_init(gtt_convert_options *opts);

typedef struct gtt_convert_report {
    uint64_t input_bytes;   /* MPEG payload read */
    uint64_t output_bytes;  /* MPEG payload written */
    uint64_t samples;       /* decoded samples per channel, at the source rate */
    uint32_t input_frames;  /* frames decoded */
    uint32_t output_frames; /* frames encoded */
    int source_rate;
    int source_channels;
    int source_bitrate_kbps;
    int target_rate;
    int target_channels;
    int target_bitrate_kbps;
    int converted;          /* 0: the payload was copied as it came */
    int source_kind;        /* gtt_audio_kind of the input as detected */
    uint64_t source_id3_bytes; /* leading ID3v2 bytes skipped by seeking */
    uint32_t skipped_frames; /* frames dropped as undecodable (junk/truncated) */
    uint64_t skipped_bytes;  /* payload bytes those frames occupied */
    int source_is_vbr;       /* Xing/Info/VBRI seen: the duration check is off */
} gtt_convert_report;

typedef void (*gtt_convert_progress_fn)(void *user, uint64_t done,
                                        uint64_t total);

/*
 * Streams the MPEG payload at [offset, offset + size) of `in` to `out`,
 * converting it to the target format. `out` receives bare MPEG frames: no ID3
 * tag and no Xing/LAME header frame, so the game's decoder starts on audio.
 *
 * Leading ID3v2 tags (of any size, including stacked ones and a footer) are
 * skipped by seeking, so a 2 MB cover art costs two small reads and the frames
 * reach the decoder directly.
 *
 * Returns GTT_ERR_FORMAT when the payload is not MP3/WAV (an M4A or WebM file
 * renamed to .mp3 says so in the message) or has no decodable frame,
 * GTT_ERR_UNSUPPORTED for an input or target the code cannot handle (an odd
 * rate, a WAV format that is not PCM/float) and GTT_ERR_IO on a failure.
 * Nothing is ever copied through unverified: a file the game cannot decode is
 * reported, because installing it produces slow-motion playback.
 */
gtt_status gtt_convert_stream(gtt_stream *in, uint64_t offset, uint64_t size,
                              gtt_stream *out, const gtt_convert_options *opts,
                              gtt_convert_report *report,
                              gtt_convert_progress_fn progress,
                              void *progress_user, gtt_error *err);

/* 1 when a plain copy is already correct for this target. */
int gtt_convert_is_passthrough(const gtt_audio_info *info,
                               const gtt_convert_options *opts);

/*
 * Size of the payload gtt_convert_stream() will write. Byte exact for a
 * passthrough; for a conversion it derives the duration from the bitrate and
 * rounds up, so a caller reserving space is never short.
 */
uint64_t gtt_convert_estimate_bytes(const gtt_audio_info *info,
                                    uint64_t input_bytes,
                                    const gtt_convert_options *opts);

/* Bytes of heap the converter allocates, for the low-RAM guarantee tests. */
uint64_t gtt_convert_workspace_bytes(void);

#ifdef __cplusplus
}
#endif

#endif /* GTT_CONVERT_H */
