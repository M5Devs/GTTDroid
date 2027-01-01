/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * ID3v2 (leading) and ID3v1 (trailing) removal. Only headers and trailers are
 * read, so a 50 MB track costs two small reads plus the streaming copy.
 *
 * ID3v2 layout: "ID3", version(1), revision(1), flags(1), size(4 synchsafe),
 * then `size` bytes of tag body. When flag bit 0x10 is set a 10 byte footer
 * follows the body.
 *
 * ID3v1 is the last 128 bytes ("TAG"). An optional "TAG+" enhanced tag of 227
 * bytes may sit directly in front of it.
 */

#include "gtt/gtt_id3.h"

#include <string.h>

#define ID3V2_HEADER 10u
#define ID3V2_FOOTER 10u
#define ID3V1_TRAILER 128u
#define ID3V1_PLUS 227u

static void clear_range(gtt_id3_range *out, uint64_t file_size) {
    memset(out, 0, sizeof(*out));
    out->audio_offset = 0;
    out->audio_size = file_size;
}

static int is_synchsafe(const uint8_t *p) {
    return (p[0] | p[1] | p[2] | p[3]) < 0x80;
}

static uint32_t synchsafe_to_u32(const uint8_t *p) {
    return ((uint32_t)(p[0] & 0x7F) << 21) | ((uint32_t)(p[1] & 0x7F) << 14) |
           ((uint32_t)(p[2] & 0x7F) << 7) | (uint32_t)(p[3] & 0x7F);
}

gtt_status gtt_id3_scan(gtt_stream *in, uint64_t file_size, gtt_id3_range *out,
                        gtt_error *err) {
    uint8_t head[ID3V2_HEADER];
    uint8_t tail[ID3V1_TRAILER];
    uint64_t leading = 0;
    uint64_t trailing = 0;
    size_t got = 0;
    gtt_status st;

    if (in == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid ID3 scan arguments");
    }
    clear_range(out, file_size);
    if (file_size < ID3V2_HEADER) {
        return GTT_OK;
    }

    /*
     * Taggers that append instead of replacing leave several ID3v2 tags in a
     * row; the game still receives bare frames only if all of them go.
     */
    for (;;) {
        uint64_t tag_size;

        st = gtt_stream_seek(in, (int64_t)leading, GTT_SEEK_SET);
        if (st == GTT_OK) {
            st = gtt_stream_read(in, head, sizeof(head), &got);
        }
        if (st != GTT_OK) {
            return gtt_error_set(err, st, (int64_t)leading,
                                 "cannot read the ID3v2 header");
        }
        if (got < 4 || memcmp(head, "ID3", 3) != 0) {
            break;
        }
        if (got < sizeof(head)) {
            return gtt_error_set(err, GTT_ERR_TRUNCATED, (int64_t)leading,
                                 "the ID3v2 header is cut short");
        }
        if (head[3] == 0xFF || head[4] == 0xFF || !is_synchsafe(head + 6)) {
            return gtt_error_set(err, GTT_ERR_FORMAT, (int64_t)leading,
                                 "malformed ID3v2 header");
        }
        tag_size = (uint64_t)ID3V2_HEADER + synchsafe_to_u32(head + 6);
        if ((head[5] & 0x10u) != 0) {
            tag_size += ID3V2_FOOTER;
        }
        if (tag_size > file_size - leading) {
            return gtt_error_set(err, GTT_ERR_FORMAT, (int64_t)leading,
                                 "ID3v2 tag claims %llu bytes of a %llu byte "
                                 "file",
                                 (unsigned long long)tag_size,
                                 (unsigned long long)(file_size - leading));
        }
        leading += tag_size;
        out->has_v2 = 1;
        if (out->tags_seen < 8) {
            out->tags_seen += 1;
        }
        if (out->has_v2 && leading >= file_size) {
            break;
        }
    }

    if (file_size >= leading + ID3V1_TRAILER) {
        st = gtt_stream_seek(in, (int64_t)(file_size - ID3V1_TRAILER),
                             GTT_SEEK_SET);
        if (st == GTT_OK) {
            st = gtt_stream_read(in, tail, sizeof(tail), &got);
        }
        if (st != GTT_OK) {
            return gtt_error_set(err, st, (int64_t)leading,
                                 "cannot read the ID3v1 trailer");
        }
        if (got == sizeof(tail) && memcmp(tail, "TAG", 3) == 0 &&
            memcmp(tail, "TAG+", 4) != 0) {
            trailing = ID3V1_TRAILER;
            out->has_v1 = 1;
            if (file_size >= leading + trailing + ID3V1_PLUS) {
                uint8_t plus[4];
                st = gtt_stream_seek(
                    in, (int64_t)(file_size - trailing - ID3V1_PLUS),
                    GTT_SEEK_SET);
                if (st == GTT_OK) {
                    st = gtt_stream_read(in, plus, sizeof(plus), &got);
                }
                if (st != GTT_OK) {
                    return gtt_error_set(err, st, (int64_t)leading,
                                         "cannot read the TAG+ block");
                }
                if (got == sizeof(plus) && memcmp(plus, "TAG+", 4) == 0) {
                    trailing += ID3V1_PLUS;
                }
            }
        }
    }

    out->leading_bytes = (uint32_t)leading;
    out->trailing_bytes = (uint32_t)trailing;
    out->audio_offset = leading;
    out->audio_size = file_size - leading - trailing;
    if (out->audio_size == 0) {
        return gtt_error_set(err, GTT_ERR_FORMAT, (int64_t)leading,
                             "'%llu' bytes of audio left after removing tags",
                             (unsigned long long)out->audio_size);
    }
    return GTT_OK;
}

gtt_status gtt_id3_copy_audio(gtt_stream *in, gtt_stream *out,
                              const gtt_id3_range *range, uint8_t *buf,
                              size_t buf_size, gtt_error *err) {
    if (in == NULL || out == NULL || range == NULL || buf == NULL ||
        buf_size == 0) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid ID3 copy arguments");
    }
    {
        gtt_status st = gtt_stream_seek(in, (int64_t)range->audio_offset,
                                        GTT_SEEK_SET);
        if (st != GTT_OK) {
            return gtt_error_set(err, st, (int64_t)range->audio_offset,
                                 "cannot seek to the audio payload");
        }
    }
    return gtt_stream_copy(in, out, range->audio_size, buf, buf_size, NULL,
                           err);
}
