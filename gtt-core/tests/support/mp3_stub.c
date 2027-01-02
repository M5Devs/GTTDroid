/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "support/mp3_stub.h"

size_t gtt_test_mp3_frames_at(unsigned char *buf, size_t len, int rate,
                              int mono) {
    size_t frame_bytes;
    size_t at;
    unsigned rate_idx;

    if (rate == 48000) {
        rate_idx = 1;
    } else if (rate == 32000) {
        rate_idx = 2;
    } else {
        rate_idx = 0; /* 44100 */
        rate = 44100;
    }
    /* 128 kbit/s at the requested rate: 144 * bitrate / rate. */
    frame_bytes = (size_t)(144u * 128000u / (unsigned)rate);
    for (at = 0; at + 4 <= len; at += frame_bytes) {
        buf[at] = 0xFF;
        buf[at + 1] = 0xFB; /* MPEG-1, Layer III */
        buf[at + 2] = (unsigned char)(0x90u | (rate_idx << 2)); /* 128 kbit/s */
        buf[at + 3] = (unsigned char)(mono ? 0xC0 : 0x00);
    }
    /* Keep the filler away from 0xFF so headers stay the only sync words. */
    for (at = 0; at < len; at++) {
        if ((at % frame_bytes) >= 4) {
            buf[at] = (unsigned char)((at * 7u + 0x21u) & 0x7F);
        }
    }
    return len;
}

size_t gtt_test_mp3_frames(unsigned char *buf, size_t len, int mono) {
    return gtt_test_mp3_frames_at(buf, len, 44100, mono);
}
