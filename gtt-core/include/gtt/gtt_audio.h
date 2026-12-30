/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_AUDIO_H
#define GTT_AUDIO_H

#include <stddef.h>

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
} gtt_audio_info;

/*
 * Inspects the first bytes of an audio file. Only the header is examined, so
 * callers can pass a small prefix. name is used to pick the expected format
 * when the signature is ambiguous.
 */
void gtt_audio_probe(const void *data, size_t len, const char *name,
                     gtt_audio_info *out);

#ifdef __cplusplus
}
#endif

#endif /* GTT_AUDIO_H */
