/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * What is this file, really?
 *
 * Downloader apps hand out `(MP3_160K).mp3` files that are wrapped in an ID3v2
 * tag of 100 KB .. 2 MB (embedded cover art) or that are not MP3 at all. A
 * probe that reads a fixed prefix therefore reports "no MPEG frame" for a
 * perfectly good track, and the installer then copies a 44.1 kHz stereo file
 * into a 32 kHz mono slot, which the game plays in slow motion.
 *
 * So: skip ID3v2 tags of any size by seeking, demand two consecutive MPEG
 * frames before believing a sync word, and name the container when the bytes
 * belong to something else.
 */

#include "gtt_audio.h"

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ID3V2_HEADER 10u
#define ID3V2_FOOTER 10u
#define ID3V2_MAX_TAGS 8
#define GTT_AUDIO_SCAN (256u * 1024u)

static int has_prefix(const uint8_t *p, size_t len, const char *sig,
                      size_t sig_len) {
    return len >= sig_len && memcmp(p, sig, sig_len) == 0;
}

static int extension_is(const char *name, const char *ext) {
    size_t nlen;
    size_t elen;
    size_t i;
    if (name == NULL) {
        return 0;
    }
    nlen = strlen(name);
    elen = strlen(ext);
    if (nlen < elen) {
        return 0;
    }
    name += nlen - elen;
    for (i = 0; i < elen; i++) {
        char a = name[i];
        char b = ext[i];
        if (a >= 'A' && a <= 'Z') {
            a = (char)(a - 'A' + 'a');
        }
        if (b >= 'A' && b <= 'Z') {
            b = (char)(b - 'A' + 'a');
        }
        if (a != b) {
            return 0;
        }
    }
    return 1;
}

/* --------------------------------------------------------------- mpeg */

typedef struct mp3_frame {
    int version; /* 1, 2 or 25 */
    int layer;   /* 1..3 */
    int sample_rate;
    int channels;
    int bitrate_kbps;
    size_t length; /* the whole frame, header included */
} mp3_frame;

static const int k_br_v1_l1[16] = {0,  32, 64,  96,  128, 160, 192, 224,
                                   256, 288, 320, 352, 384, 416, 448, 0};
static const int k_br_v1_l2[16] = {0,  32, 48, 56,  64,  80, 96,  112,
                                   128, 160, 192, 224, 256, 320, 384, 0};
static const int k_br_v1_l3[16] = {0,  32, 40,  48,  56,  64, 80,  96,
                                   112, 128, 160, 192, 224, 256, 320, 0};
static const int k_br_lsf_l1[16] = {0,  32, 48, 56,  64,  80, 96,  112,
                                    128, 144, 160, 176, 192, 224, 256, 0};
static const int k_br_lsf_l23[16] = {0, 8,  16, 24, 32, 40, 48,  56,
                                     64, 80, 96, 112, 128, 144, 160, 0};
static const int k_rate_v1[4] = {44100, 48000, 32000, 0};
static const int k_rate_v2[4] = {22050, 24000, 16000, 0};
static const int k_rate_v25[4] = {11025, 12000, 8000, 0};

/*
 * Parses one MPEG audio header. Returns 0 for anything that cannot be a real
 * frame (reserved version, reserved layer, free format, bad rate/emphasis).
 */
static int mp3_parse_frame(const uint8_t *p, size_t avail, mp3_frame *out) {
    unsigned version;
    unsigned layer_bits;
    unsigned bitrate_idx;
    unsigned rate_idx;
    unsigned padding;
    int bitrate;
    int rate;
    int layer;

    if (avail < 4 || p[0] != 0xFF || (p[1] & 0xE0u) != 0xE0u) {
        return 0;
    }
    version = (p[1] >> 3) & 0x3u;
    layer_bits = (p[1] >> 1) & 0x3u;
    bitrate_idx = (p[2] >> 4) & 0xFu;
    rate_idx = (p[2] >> 2) & 0x3u;
    padding = (p[2] >> 1) & 0x1u;
    if (version == 1 || layer_bits == 0 || bitrate_idx == 0 ||
        bitrate_idx == 15 || rate_idx == 3) {
        return 0;
    }
    if ((p[3] & 0x3u) == 2) {
        return 0; /* emphasis value 2 is reserved */
    }
    if (version == 3) {
        rate = k_rate_v1[rate_idx];
        bitrate = layer_bits == 3
                      ? k_br_v1_l1[bitrate_idx]
                      : (layer_bits == 2 ? k_br_v1_l2[bitrate_idx]
                                         : k_br_v1_l3[bitrate_idx]);
    } else {
        rate = version == 2 ? k_rate_v2[rate_idx] : k_rate_v25[rate_idx];
        bitrate = layer_bits == 3 ? k_br_lsf_l1[bitrate_idx]
                                  : k_br_lsf_l23[bitrate_idx];
    }
    if (rate <= 0 || bitrate <= 0) {
        return 0;
    }
    layer = (int)(4u - layer_bits);
    memset(out, 0, sizeof(*out));
    out->version = version == 3 ? 1 : (version == 2 ? 2 : 25);
    out->layer = layer;
    out->sample_rate = rate;
    out->bitrate_kbps = bitrate;
    out->channels = ((p[3] >> 6) & 0x3u) == 3 ? 1 : 2;
    if (layer == 1) {
        out->length = ((size_t)(12 * bitrate * 1000 / rate) + padding) * 4u;
    } else if (layer == 2) {
        out->length = (size_t)(144 * bitrate * 1000 / rate) + padding;
    } else {
        const int factor = out->version == 1 ? 144 : 72;
        out->length = (size_t)(factor * bitrate * 1000 / rate) + padding;
    }
    return out->length >= 4 ? 1 : 0;
}

/*
 * Finds a frame whose *successor* is also a frame of the same version, layer
 * and rate. A single 0xFF 0xFB inside cover art has no such successor, which
 * is what keeps a JPEG from being taken for audio.
 *
 * A lone frame is only accepted when it starts the scan window and runs to the
 * end of it -- that is a one-frame file, not a random match.
 */
static int find_frame_pair(const uint8_t *p, size_t len, mp3_frame *out) {
    size_t i;
    mp3_frame first;

    for (i = 0; i + 4 <= len; i++) {
        if (p[i] != 0xFF) {
            continue;
        }
        if (!mp3_parse_frame(p + i, len - i, &first)) {
            continue;
        }
        if (i + first.length + 4 <= len) {
            mp3_frame next;
            if (mp3_parse_frame(p + i + first.length, len - i - first.length,
                                &next) &&
                next.version == first.version && next.layer == first.layer &&
                next.sample_rate == first.sample_rate) {
                *out = first;
                return 1;
            }
            continue;
        }
        if (i == 0 && i + first.length >= len) {
            *out = first;
            return 1;
        }
    }
    return 0;
}

/* --------------------------------------------------------------- id3 */

/*
 * Total bytes of the ID3v2 tag at p (header + body + optional footer), or 0
 * when the header is malformed.
 */
static uint64_t id3v2_tag_bytes(const uint8_t *p, size_t avail) {
    uint32_t size;

    if (avail < ID3V2_HEADER || memcmp(p, "ID3", 3) != 0) {
        return 0;
    }
    if (p[3] == 0xFF || p[4] == 0xFF) {
        return 0; /* version/revision 0xFF is not valid */
    }
    if (((p[6] | p[7] | p[8] | p[9]) & 0x80u) != 0) {
        return 0; /* not synchsafe */
    }
    size = ((uint32_t)(p[6] & 0x7F) << 21) | ((uint32_t)(p[7] & 0x7F) << 14) |
           ((uint32_t)(p[8] & 0x7F) << 7) | (uint32_t)(p[9] & 0x7F);
    /* The size counts the tag body only; a footer flag adds 10 more bytes. */
    return (uint64_t)ID3V2_HEADER + (uint64_t)size +
           ((p[5] & 0x10u) != 0 ? (uint64_t)ID3V2_FOOTER : 0u);
}

/* ----------------------------------------------------------- containers */

static gtt_audio_kind sniff_container(const uint8_t *p, size_t len) {
    if (len >= 12 && memcmp(p, "RIFF", 4) == 0 && memcmp(p + 8, "WAVE", 4) == 0) {
        return GTT_AUDIO_WAV;
    }
    if (len >= 12 && memcmp(p + 4, "ftyp", 4) == 0) {
        return GTT_AUDIO_M4A;
    }
    if (has_prefix(p, len, "fLaC", 4)) {
        return GTT_AUDIO_FLAC;
    }
    if (has_prefix(p, len, "OggS", 4)) {
        return GTT_AUDIO_OGG;
    }
    if (len >= 4 && p[0] == 0x1A && p[1] == 0x45 && p[2] == 0xDF &&
        p[3] == 0xA3) {
        return GTT_AUDIO_WEBM;
    }
    /* ADTS: 12 sync bits and layer 00, which no MPEG audio frame uses. */
    if (len >= 2 && p[0] == 0xFF && (p[1] & 0xF6u) == 0xF0u) {
        return GTT_AUDIO_AAC;
    }
    return GTT_AUDIO_UNKNOWN;
}

const char *gtt_audio_kind_name(gtt_audio_kind kind) {
    switch (kind) {
        case GTT_AUDIO_MP3:
            return "MP3";
        case GTT_AUDIO_WAV:
            return "WAV";
        case GTT_AUDIO_M4A:
            return "M4A/MP4";
        case GTT_AUDIO_WEBM:
            return "WebM/Matroska";
        case GTT_AUDIO_OGG:
            return "OGG";
        case GTT_AUDIO_FLAC:
            return "FLAC";
        case GTT_AUDIO_AAC:
            return "AAC (ADTS)";
        case GTT_AUDIO_UNKNOWN:
        default:
            return "unknown";
    }
}

/* ----------------------------------------------------------------- wav */

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void probe_wav(const uint8_t *p, size_t len, gtt_audio_info *out) {
    size_t pos = 12;

    out->kind = GTT_AUDIO_WAV;
    while (pos + 8 <= len) {
        uint32_t chunk_size = rd32(p + pos + 4);
        const uint8_t *body = p + pos + 8;
        if (memcmp(p + pos, "fmt ", 4) == 0 && chunk_size >= 16 &&
            pos + 8 + 16 <= len) {
            unsigned format = (unsigned)(body[0] | (body[1] << 8));
            unsigned bits = (unsigned)(body[14] | (body[15] << 8));
            out->channels = (int)(body[2] | (body[3] << 8));
            out->sample_rate = (int)rd32(body + 4);
            if (out->sample_rate > 0 && out->channels > 0 && bits > 0) {
                out->bitrate_kbps =
                    (int)((uint64_t)out->sample_rate * (uint64_t)out->channels *
                          (uint64_t)bits / 1000u);
            }
            if (format == 0xFFFEu && pos + 8 + 26 <= len) {
                format = (unsigned)(body[24] | (body[25] << 8));
            }
            if (format != 1) {
                out->bitrate_kbps = 0;
            }
        }
        if (pos + 8 + (size_t)chunk_size > len) {
            break;
        }
        pos += 8u + (size_t)chunk_size + (chunk_size & 1u);
    }
}

/* -------------------------------------------------------------- probe */

static void fill_from_frame(const mp3_frame *f, gtt_audio_info *out) {
    out->kind = GTT_AUDIO_MP3;
    out->has_frame = 1;
    out->channels = f->channels;
    out->sample_rate = f->sample_rate;
    out->bitrate_kbps = f->bitrate_kbps;
    out->mpeg_version = f->version;
    out->layer = f->layer;
}

void gtt_audio_probe(const void *data, size_t len, const char *name,
                     gtt_audio_info *out) {
    const uint8_t *p = (const uint8_t *)data;
    size_t offset = 0;
    int tags = 0;
    gtt_audio_kind kind;

    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (p == NULL || len == 0) {
        return;
    }

    kind = sniff_container(p, len);
    if (kind == GTT_AUDIO_WAV) {
        probe_wav(p, len, out);
        return;
    }
    if (kind != GTT_AUDIO_UNKNOWN) {
        out->kind = kind;
        return;
    }

    /* Stacked tags happen with taggers that append instead of replacing. */
    while (tags < ID3V2_MAX_TAGS && offset + ID3V2_HEADER <= len &&
           memcmp(p + offset, "ID3", 3) == 0) {
        uint64_t tag = id3v2_tag_bytes(p + offset, len - offset);
        if (tag == 0) {
            break;
        }
        out->has_id3 = 1;
        tags++;
        offset += (size_t)tag;
        if (offset > len) {
            /* The buffer ends inside the tag: the size is known, the audio is
             * not. A stream probe can seek straight to offset. */
            out->id3_bytes = offset;
            out->id3_tags = tags;
            out->kind = GTT_AUDIO_MP3;
            out->incomplete = 1;
            return;
        }
    }
    out->id3_bytes = offset;
    out->id3_tags = tags;
    if (offset >= len) {
        out->kind = tags > 0 ? GTT_AUDIO_MP3 : GTT_AUDIO_UNKNOWN;
        out->incomplete = tags > 0;
        return;
    }

    kind = sniff_container(p + offset, len - offset);
    if (kind == GTT_AUDIO_WAV) {
        probe_wav(p + offset, len - offset, out);
        return;
    }
    if (kind != GTT_AUDIO_UNKNOWN) {
        out->kind = kind;
        return;
    }
    {
        mp3_frame frame;
        if (find_frame_pair(p + offset, len - offset, &frame)) {
            fill_from_frame(&frame, out);
            return;
        }
    }
    if (tags > 0) {
        /* Audio is past the tag but not inside this buffer. */
        out->kind = GTT_AUDIO_MP3;
        out->incomplete = 1;
        return;
    }
    if (extension_is(name, ".mp3")) {
        out->kind = GTT_AUDIO_MP3;
        return;
    }
    out->kind = GTT_AUDIO_UNKNOWN;
}

/* ------------------------------------------------------------- stream */

static gtt_status scan_error(gtt_error *err, const char *what) {
    return gtt_error_set(err, GTT_ERR_IO, -1, "cannot read %s", what);
}

gtt_status gtt_audio_scan_stream(gtt_stream *stream, uint64_t offset,
                                 uint64_t size, gtt_audio_info *out,
                                 gtt_error *err) {
    uint8_t *buf = NULL;
    uint8_t head[ID3V2_HEADER];
    uint64_t skipped = 0;
    int tags = 0;
    int64_t saved = 0;
    size_t got = 0;
    gtt_status st;

    if (out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "gtt_audio_scan_stream: out is NULL");
    }
    memset(out, 0, sizeof(*out));
    if (stream == NULL || size == 0) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "gtt_audio_scan_stream: empty range");
    }
    st = gtt_stream_tell(stream, &saved);
    if (st != GTT_OK) {
        return st;
    }

    /* Walk the leading ID3v2 tags by seeking: a 2 MB cover art costs two small
     * reads, never a 2 MB buffer. */
    while (st == GTT_OK) {
        uint64_t tag;

        st = gtt_stream_seek(stream, (int64_t)(offset + skipped), GTT_SEEK_SET);
        if (st != GTT_OK) {
            break;
        }
        st = gtt_stream_read(stream, head, sizeof(head), &got);
        if (st != GTT_OK || got < 4 || memcmp(head, "ID3", 3) != 0) {
            break;
        }
        if (got < ID3V2_HEADER) {
            st = gtt_error_set(err, GTT_ERR_TRUNCATED,
                               (int64_t)(offset + skipped),
                               "the ID3v2 header is cut short");
            break;
        }
        tag = id3v2_tag_bytes(head, sizeof(head));
        if (tag == 0) {
            st = gtt_error_set(err, GTT_ERR_FORMAT,
                               (int64_t)(offset + skipped),
                               "malformed ID3v2 header");
            break;
        }
        if (tag > size - skipped) {
            st = gtt_error_set(
                err, GTT_ERR_FORMAT, (int64_t)(offset + skipped),
                "ID3v2 tag claims %llu bytes of a %llu byte file",
                (unsigned long long)tag, (unsigned long long)size);
            break;
        }
        skipped += tag;
        tags++;
        if (tags >= ID3V2_MAX_TAGS) {
            break;
        }
    }

    if (st == GTT_OK && size == skipped) {
        /* Nothing but tags: name the file and leave has_frame at 0. */
        out->kind = tags > 0 ? GTT_AUDIO_MP3 : GTT_AUDIO_UNKNOWN;
        out->has_id3 = tags > 0 ? 1 : 0;
        out->id3_bytes = skipped;
        out->id3_tags = tags;
    } else if (st == GTT_OK) {
        uint64_t audio_at = offset + skipped;
        uint64_t audio_size = size - skipped;
        size_t want = audio_size < GTT_AUDIO_SCAN ? (size_t)audio_size
                                                  : (size_t)GTT_AUDIO_SCAN;

        buf = (uint8_t *)malloc(want);
        if (buf == NULL) {
            st = gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                               "out of memory");
        } else {
            st = gtt_stream_seek(stream, (int64_t)audio_at, GTT_SEEK_SET);
            if (st == GTT_OK) {
                st = gtt_stream_read(stream, buf, want, &got);
            }
            if (st == GTT_OK) {
                gtt_audio_probe(buf, got, NULL, out);
                /* The probe saw the payload only; restore what we know. */
                out->has_id3 = tags > 0 ? 1 : out->has_id3;
                out->id3_bytes = skipped;
                out->id3_tags = tags;
                out->incomplete = 0;
            }
        }
    }
    {
        gtt_status back = gtt_stream_seek(stream, saved, GTT_SEEK_SET);
        if (st == GTT_OK) {
            st = back;
        }
    }
    free(buf);
    if (st != GTT_OK) {
        return st == GTT_ERR_IO ? scan_error(err, "the audio range") : st;
    }
    return GTT_OK;
}

int gtt_audio_matches(const gtt_audio_info *info, int sample_rate,
                      int channels) {
    if (info == NULL || sample_rate <= 0 || channels <= 0) {
        return 0;
    }
    if (!info->has_frame || info->sample_rate <= 0 || info->channels <= 0) {
        return 0;
    }
    return info->sample_rate == sample_rate && info->channels == channels;
}

void gtt_audio_rate_label(int sample_rate, char *buf, size_t len) {
    if (buf == NULL || len == 0) {
        return;
    }
    if (sample_rate <= 0) {
        snprintf(buf, len, "?");
    } else if (sample_rate % 1000 == 0) {
        snprintf(buf, len, "%d", sample_rate / 1000);
    } else if (sample_rate % 100 == 0) {
        snprintf(buf, len, "%d.%d", sample_rate / 1000,
                 (sample_rate % 1000) / 100);
    } else {
        int hundredths = ((sample_rate % 1000) * 100 + 500) / 1000;
        if (hundredths > 99) {
            hundredths = 99;
        }
        snprintf(buf, len, "%d.%02d", sample_rate / 1000, hundredths);
    }
}

void gtt_audio_format_label(int sample_rate, int channels, char *buf,
                            size_t len) {
    char rate[16];
    if (buf == NULL || len == 0) {
        return;
    }
    gtt_audio_rate_label(sample_rate, rate, sizeof(rate));
    snprintf(buf, len, "%s kHz %s", rate,
             channels == 1 ? "mono" : (channels == 2 ? "stereo" : "? ch"));
}
