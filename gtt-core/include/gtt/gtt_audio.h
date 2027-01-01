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

/*
 * Containers are named by what the bytes are, not by the file extension:
 * phone downloaders hand out `.mp3` files that are really M4A/AAC, WebM or
 * Ogg, and calling those "unreadable" hides the one thing the user can act on.
 */
typedef enum gtt_audio_kind {
    GTT_AUDIO_UNKNOWN = 0,
    GTT_AUDIO_MP3 = 1,
    GTT_AUDIO_WAV = 2,
    GTT_AUDIO_M4A = 3,  /* ftyp: MP4 / M4A / AAC in an MP4 box     */
    GTT_AUDIO_WEBM = 4, /* EBML: WebM / Matroska, usually Opus  */
    GTT_AUDIO_OGG = 5,  /* OggS: Vorbis or Opus                 */
    GTT_AUDIO_FLAC = 6,
    GTT_AUDIO_AAC = 7 /* raw ADTS: no container box at all */
} gtt_audio_kind;

/* "MP3", "WAV", "M4A/MP4", "WebM/Matroska", "OGG", "FLAC", "AAC (ADTS)",
 * "unknown" -- ASCII, for logs, the CLI and tests. */
const char *gtt_audio_kind_name(gtt_audio_kind kind);

typedef struct gtt_audio_info {
    gtt_audio_kind kind;
    int channels;     /* 0 when unknown */
    int sample_rate;  /* Hz, 0 when unknown */
    int bitrate_kbps; /* 0 when unknown */
    int has_id3;      /* MP3 only: ID3v2 tag(s) at the start */
    int is_vbr;       /* MP3 only: Xing/Info/VBRI header seen */
    int has_frame;    /* MP3 only: Layer III frames confirmed */
    int mpeg_version; /* MP3 only: 1, 2 or 25; 0 when unknown */
    int layer;        /* MP3 only: 1..3; 0 when unknown */
    /* Added for large ID3 handling; kept last so the first fields stay put. */
    uint64_t id3_bytes; /* leading ID3v2 bytes skipped before the audio */
    int id3_tags;       /* how many stacked ID3v2 tags were skipped */
    int incomplete;     /* the buffer ended inside what this file declares,
                         * so a stream probe (gtt_audio_scan_stream) must be
                         * used for the real answer */
} gtt_audio_info;

/*
 * Inspects a memory buffer that starts at the beginning of the file (or at the
 * offset the caller chose). Only the header is examined, so callers can pass a
 * prefix; when the prefix ends inside an ID3v2 tag `incomplete` is set and the
 * stream probe below must be used instead.
 *
 * `name` is only a hint for a signature-less `.mp3`; it never overrides the
 * bytes. Returns as much as the buffer allows: a 2 MB cover art tag yields
 * kind MP3 with `id3_bytes` set and no frame, which is `incomplete`, not an
 * unreadable file.
 */
void gtt_audio_probe(const void *data, size_t len, const char *name,
                     gtt_audio_info *out);

/*
 * Probes a byte range of an open stream (an OBB window, a SAF descriptor, a
 * plain file) and restores the stream position.
 *
 * ID3v2 tags of any size are skipped by seeking (synchsafe size, optional
 * footer, stacked tags), then up to 256 KiB is scanned for two consecutive
 * MPEG frames with a matching version/layer/rate -- a lone 0xFF 0xFB inside
 * cover art is not audio. When no frame is found the bytes are sniffed for a
 * disguised container (ftyp/EBML/OggS/fLaC/RIFF/ADTS) so the caller can say
 * "this is an M4A file" instead of "unreadable".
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
