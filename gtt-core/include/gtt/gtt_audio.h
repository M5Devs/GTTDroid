/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_AUDIO_H
#define GTT_AUDIO_H

#include <stddef.h>
#include <stdint.h>

#include "gtt/gtt.h"
#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum gtt_audio_kind {
    GTT_AUDIO_UNKNOWN = 0,
    GTT_AUDIO_MP3 = 1,
    GTT_AUDIO_WAV = 2
} gtt_audio_kind;

typedef struct gtt_audio_info {
    gtt_audio_kind kind;
    int channels;     /* 0 when unknown */
    int sample_rate;  /* Hz, 0 when unknown */
    int bitrate_kbps; /* 0 when unknown */
    int has_id3;      /* MP3 only: ID3v2 tag at the start */
    int is_vbr;       /* MP3 only: Xing/Info/VBRI header seen */
    int has_frame;    /* MP3 only: a valid Layer III sync was parsed */
    int mpeg_version; /* MP3 only: 1, 2 or 25; 0 when unknown */
    int layer;        /* MP3 only: 1..3; 0 when unknown */
} gtt_audio_info;

/*
 * Inspects the first bytes of an audio file. Only the header is examined, so
 * callers can pass a small prefix. name is used to pick the expected format
 * when the signature is ambiguous.
 */
void gtt_audio_probe(const void *data, size_t len, const char *name,
                     gtt_audio_info *out);

/*
 * Probes a byte range of an open stream (an OBB window, a SAF descriptor, a
 * plain file): reads at most 64 KiB from `offset` and restores the stream
 * position. Used to read the parameters of a station slot without extracting
 * the 50 MB payload it belongs to.
 */
gtt_status gtt_audio_scan_stream(gtt_stream *stream, uint64_t offset,
                                 uint64_t size, gtt_audio_info *out,
                                 gtt_error *err);

/* 1 when the probed file already plays correctly in a slot of this format. */
int gtt_audio_matches(const gtt_audio_info *info, int sample_rate,
                      int channels);

/*
 * "44.1 kHz stereo" or "32 kHz mono" (ASCII, for logs, the CLI and tests; the
 * UI localizes its own labels). Truncates when buf is too small.
 */
void gtt_audio_format_label(int sample_rate, int channels, char *buf,
                            size_t len);

/* Renders a sample rate the way the labels above do: "44.1", "32", "22.05". */
void gtt_audio_rate_label(int sample_rate, char *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* GTT_AUDIO_H */
