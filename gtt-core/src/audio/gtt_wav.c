/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * RIFF/WAVE input for the slot converter.
 *
 * The packer accepts `.wav` files as readily as `.mp3`, so refusing them at
 * install time (or worse, copying raw PCM into a slot the game feeds to an
 * MP3 decoder) is not an option. The chunk walk reads headers only; the data
 * chunk is streamed through a fixed buffer and converted to int16, which is
 * what the resampler and the encoder work on.
 */

#include "gtt_wav.h"

#include <string.h>

#define WAV_CHUNK_HEADER 8u
#define WAV_FMT_MAX 40u

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

gtt_status gtt_wav_scan(gtt_stream *in, uint64_t offset, uint64_t size,
                        gtt_wav_info *out, gtt_error *err) {
    uint8_t head[12];
    uint64_t pos = offset + 12;
    uint64_t end = offset + size;
    int64_t saved = 0;
    gtt_status st;

    if (in == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid WAV scan arguments");
    }
    memset(out, 0, sizeof(*out));
    if (size < 12) {
        return gtt_error_set(err, GTT_ERR_TRUNCATED, (int64_t)offset,
                             "a WAV file needs at least 12 bytes");
    }
    st = gtt_stream_tell(in, &saved);
    if (st != GTT_OK) {
        return st;
    }
    st = gtt_stream_seek(in, (int64_t)offset, GTT_SEEK_SET);
    if (st == GTT_OK) {
        st = gtt_stream_read_exact(in, head, sizeof(head), err);
    }
    if (st == GTT_OK && (memcmp(head, "RIFF", 4) != 0 ||
                         memcmp(head + 8, "WAVE", 4) != 0)) {
        st = gtt_error_set(err, GTT_ERR_FORMAT, (int64_t)offset,
                           "not a RIFF/WAVE file");
    }
    while (st == GTT_OK && pos + WAV_CHUNK_HEADER <= end) {
        uint8_t chunk[WAV_CHUNK_HEADER];
        uint32_t chunk_size;

        st = gtt_stream_seek(in, (int64_t)pos, GTT_SEEK_SET);
        if (st == GTT_OK) {
            st = gtt_stream_read_exact(in, chunk, sizeof(chunk), err);
        }
        if (st != GTT_OK) {
            break;
        }
        chunk_size = rd32(chunk + 4);
        if (memcmp(chunk, "fmt ", 4) == 0 && chunk_size >= 16) {
            uint8_t fmt[WAV_FMT_MAX];
            size_t want = chunk_size < WAV_FMT_MAX ? chunk_size : WAV_FMT_MAX;
            st = gtt_stream_read_exact(in, fmt, want, err);
            if (st != GTT_OK) {
                break;
            }
            out->format = (int)rd16(fmt);
            out->channels = (int)rd16(fmt + 2);
            out->sample_rate = (int)rd32(fmt + 4);
            out->block_align = rd16(fmt + 12);
            out->bits = (int)rd16(fmt + 14);
            if (out->format == 0xFFFE && want >= 26) {
                /* WAVE_FORMAT_EXTENSIBLE: the real format is in the GUID. */
                out->format = (int)rd16(fmt + 24);
            }
        } else if (memcmp(chunk, "data", 4) == 0) {
            uint64_t start = pos + WAV_CHUNK_HEADER;
            uint64_t want = chunk_size;
            if (want == 0 || want == 0xFFFFFFFFull || start + want > end) {
                want = end > start ? end - start : 0;
            }
            out->data_offset = start;
            out->data_size = want;
            break;
        }
        pos += WAV_CHUNK_HEADER + chunk_size + (chunk_size & 1u);
    }
    {
        gtt_status back = gtt_stream_seek(in, saved, GTT_SEEK_SET);
        if (st == GTT_OK) {
            st = back;
        }
    }
    if (st != GTT_OK) {
        return st;
    }
    if (out->sample_rate <= 0 || out->channels <= 0 ||
        (out->channels != 1 && out->channels != 2)) {
        return gtt_error_set(err, GTT_ERR_FORMAT, (int64_t)offset,
                             "the WAV header has no usable fmt chunk");
    }
    if (out->format != 1 && out->format != 3) {
        return gtt_error_set(err, GTT_ERR_UNSUPPORTED, (int64_t)offset,
                             "WAV format %d is not PCM or float",
                             out->format);
    }
    if (out->bits != 8 && out->bits != 16 && out->bits != 24 &&
        out->bits != 32) {
        return gtt_error_set(err, GTT_ERR_UNSUPPORTED, (int64_t)offset,
                             "WAV samples of %d bits are not supported",
                             out->bits);
    }
    if (out->format == 3 && out->bits != 32) {
        return gtt_error_set(err, GTT_ERR_UNSUPPORTED, (int64_t)offset,
                             "only 32-bit float WAV is supported");
    }
    if (out->data_size == 0) {
        return gtt_error_set(err, GTT_ERR_FORMAT, (int64_t)offset,
                             "the WAV file has no data chunk");
    }
    return GTT_OK;
}

static void to_int16(const uint8_t *src, int format, int bits, int16_t *dst,
                     size_t samples) {
    size_t i;
    if (format == 3) {
        for (i = 0; i < samples; i++) {
            float f;
            memcpy(&f, src + i * 4u, sizeof(f));
            if (f > 1.0f) {
                f = 1.0f;
            } else if (f < -1.0f) {
                f = -1.0f;
            }
            dst[i] = (int16_t)(f * 32767.0f);
        }
        return;
    }
    switch (bits) {
        case 8:
            for (i = 0; i < samples; i++) {
                dst[i] = (int16_t)(((int)src[i] - 128) << 8);
            }
            break;
        case 16:
            for (i = 0; i < samples; i++) {
                dst[i] = (int16_t)(src[i * 2] | (src[i * 2 + 1] << 8));
            }
            break;
        case 24:
            for (i = 0; i < samples; i++) {
                int32_t v = (int32_t)(src[i * 3]) |
                            ((int32_t)(src[i * 3 + 1]) << 8) |
                            ((int32_t)(src[i * 3 + 2]) << 16);
                if (v & 0x800000) {
                    v |= (int32_t)0xFF000000;
                }
                dst[i] = (int16_t)(v >> 8);
            }
            break;
        default:
            for (i = 0; i < samples; i++) {
                int32_t v = (int32_t)rd32(src + i * 4u);
                dst[i] = (int16_t)(v >> 16);
            }
            break;
    }
}

gtt_status gtt_wav_decode(gtt_stream *in, const gtt_wav_info *info,
                          gtt_pcm_sink sink, void *user, uint8_t *read_buf,
                          size_t read_size, int16_t *scratch,
                          size_t scratch_samples, uint64_t *out_frames,
                          gtt_error *err) {
    uint64_t done = 0;
    uint64_t frames_total = 0;
    size_t block;
    gtt_status st;

    if (in == NULL || info == NULL || sink == NULL || read_buf == NULL ||
        scratch == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid WAV decode arguments");
    }
    if (out_frames != NULL) {
        *out_frames = 0;
    }
    block = (size_t)info->block_align;
    if (block == 0) {
        block = (size_t)((info->bits / 8) * info->channels);
    }
    if (block == 0 || scratch_samples < block) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "the WAV block alignment does not fit");
    }
    read_size -= read_size % block;
    if (read_size < block) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "the read buffer is smaller than one WAV frame");
    }
    st = gtt_stream_seek(in, (int64_t)info->data_offset, GTT_SEEK_SET);
    while (st == GTT_OK && done < info->data_size) {
        size_t want = info->data_size - done < read_size
                          ? (size_t)(info->data_size - done)
                          : read_size;
        size_t got = 0;
        size_t frames;

        st = gtt_stream_read(in, read_buf, want, &got);
        if (st != GTT_OK) {
            break;
        }
        if (got == 0) {
            break;
        }
        done += got;
        got -= got % block;
        frames = got / block;
        if (frames == 0) {
            break;
        }
        to_int16(read_buf, info->format, info->bits, scratch,
                 frames * (size_t)info->channels);
        st = sink(user, scratch, info->channels, frames, err);
        frames_total += frames;
    }
    if (out_frames != NULL) {
        *out_frames = frames_total;
    }
    return st;
}
