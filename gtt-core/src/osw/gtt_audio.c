/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gtt_audio.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>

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

static const int k_mp3_bitrate_mpeg1_l3[16] = {0, 32, 40, 48, 56, 64, 80, 96,
                                               112, 128, 160, 192, 224, 256,
                                               320, 0};
static const int k_mp3_bitrate_lsf_l3[16] = {0, 8, 16, 24, 32, 40, 48, 56,
                                             64, 80, 96, 112, 128, 144, 160,
                                             0};
static const int k_mp3_rate_mpeg1[4] = {44100, 48000, 32000, 0};
static const int k_mp3_rate_mpeg2[4] = {22050, 24000, 16000, 0};
static const int k_mp3_rate_mpeg25[4] = {11025, 12000, 8000, 0};

/* Returns the offset of a plausible Layer III frame header, or -1. */
static long find_mp3_frame(const uint8_t *p, size_t len) {
    size_t i;
    for (i = 0; i + 4 <= len; i++) {
        unsigned b1;
        unsigned b2;
        unsigned b3;
        unsigned version;
        unsigned layer;
        unsigned bitrate_idx;
        unsigned rate_idx;

        if (p[i] != 0xFF) {
            continue;
        }
        b1 = p[i + 1];
        b2 = p[i + 2];
        b3 = p[i + 3];
        if ((b1 & 0xE0u) != 0xE0u) {
            continue;
        }
        version = (b1 >> 3) & 0x3u;
        layer = (b1 >> 1) & 0x3u;
        bitrate_idx = (b2 >> 4) & 0xFu;
        rate_idx = (b2 >> 2) & 0x3u;
        if (version == 1 || layer != 1 || bitrate_idx == 0 ||
            bitrate_idx == 15 || rate_idx == 3) {
            continue;
        }
        if ((b3 & 0x3u) == 2) {
            continue; /* emphasis value 2 is reserved */
        }
        return (long)i;
    }
    return -1;
}

static void probe_mp3(const uint8_t *p, size_t len, gtt_audio_info *out) {
    size_t offset = 0;
    long frame;

    out->kind = GTT_AUDIO_MP3;
    if (has_prefix(p, len, "ID3", 3) && len >= 10) {
        uint32_t tag_size;
        out->has_id3 = 1;
        tag_size = ((uint32_t)(p[6] & 0x7F) << 21) |
                   ((uint32_t)(p[7] & 0x7F) << 14) |
                   ((uint32_t)(p[8] & 0x7F) << 7) | (uint32_t)(p[9] & 0x7F);
        offset = 10u + (size_t)tag_size;
        if (offset >= len) {
            return; /* header only, nothing else to inspect */
        }
    }
    frame = find_mp3_frame(p + offset, len - offset);
    if (frame < 0) {
        return;
    }
    out->has_frame = 1;
    {
        const uint8_t *f = p + offset + frame;
        unsigned version = (f[1] >> 3) & 0x3u;
        unsigned layer_bits = (f[1] >> 1) & 0x3u;
        unsigned bitrate_idx = (f[2] >> 4) & 0xFu;
        unsigned rate_idx = (f[2] >> 2) & 0x3u;
        unsigned channel_mode = (f[3] >> 6) & 0x3u;

        out->channels = channel_mode == 3 ? 1 : 2;
        out->mpeg_version = version == 3 ? 1 : (version == 2 ? 2 : 25);
        /* header bits: 3 -> Layer I, 2 -> Layer II, 1 -> Layer III */
        out->layer = (int)(4u - layer_bits);
        if (version == 3) {
            out->sample_rate = k_mp3_rate_mpeg1[rate_idx];
            out->bitrate_kbps = k_mp3_bitrate_mpeg1_l3[bitrate_idx];
        } else if (version == 2) {
            out->sample_rate = k_mp3_rate_mpeg2[rate_idx];
            out->bitrate_kbps = k_mp3_bitrate_lsf_l3[bitrate_idx];
        } else if (version == 0) {
            out->sample_rate = k_mp3_rate_mpeg25[rate_idx];
            out->bitrate_kbps = k_mp3_bitrate_lsf_l3[bitrate_idx];
        }
        if (out->bitrate_kbps == 0) {
            out->is_vbr = 1;
        }
    }
}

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

static gtt_status scan_error(gtt_error *err, const char *what) {
    return gtt_error_set(err, GTT_ERR_IO, -1, "cannot read %s", what);
}

gtt_status gtt_audio_scan_stream(gtt_stream *stream, uint64_t offset,
                                 uint64_t size, gtt_audio_info *out,
                                 gtt_error *err) {
    enum { k_probe = 64u * 1024u };
    uint8_t buf[k_probe];
    int64_t saved = 0;
    size_t want;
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
    want = size < sizeof(buf) ? (size_t)size : sizeof(buf);
    st = gtt_stream_seek(stream, (int64_t)offset, GTT_SEEK_SET);
    if (st == GTT_OK) {
        st = gtt_stream_read(stream, buf, want, &got);
    }
    {
        gtt_status back = gtt_stream_seek(stream, saved, GTT_SEEK_SET);
        if (st == GTT_OK) {
            st = back;
        }
    }
    if (st != GTT_OK) {
        return scan_error(err, "the audio range");
    }
    gtt_audio_probe(buf, got, NULL, out);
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

void gtt_audio_probe(const void *data, size_t len, const char *name,
                     gtt_audio_info *out) {
    const uint8_t *p = (const uint8_t *)data;

    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (p == NULL || len == 0) {
        return;
    }
    if (has_prefix(p, len, "RIFF", 4) && len >= 12 &&
        memcmp(p + 8, "WAVE", 4) == 0) {
        probe_wav(p, len, out);
        return;
    }
    if (has_prefix(p, len, "ID3", 3) || extension_is(name, ".mp3")) {
        probe_mp3(p, len, out);
        return;
    }
    if (find_mp3_frame(p, len) >= 0) {
        probe_mp3(p, len, out);
    }
}
