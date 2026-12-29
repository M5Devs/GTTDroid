/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gtt/gtt_crc32.h"
#include "gtt_test.h"

static void test_known_vectors(void) {
    CHECK_EQ_U64(gtt_crc32(0, "", 0), 0x00000000u);
    CHECK_EQ_U64(gtt_crc32(0, "123456789", 9), 0xCBF43926u);
    CHECK_EQ_U64(gtt_crc32(0, "hello", 5), 0x3610A686u);
    CHECK_EQ_U64(gtt_crc32(0, "The quick brown fox jumps over the lazy dog",
                           43),
                 0x414FA339u);
}

static void test_incremental_matches_one_shot(void) {
    static const char payload[] =
        "GTTDroid streaming CRC-32 check: many small chunks must hash the "
        "same as a single pass over the whole buffer.";
    size_t len = sizeof(payload) - 1;
    uint32_t crc = GTT_CRC32_INIT;
    size_t pos = 0;
    size_t chunk = 1;

    while (pos < len) {
        size_t n = chunk < len - pos ? chunk : len - pos;
        crc = gtt_crc32(crc, payload + pos, n);
        pos += n;
        chunk = chunk * 3 + 1;
    }
    CHECK_EQ_U64(crc, gtt_crc32(0, payload, len));
}

static void test_null_and_zero_length(void) {
    CHECK_EQ_U64(gtt_crc32(0, NULL, 0), 0);
    CHECK_EQ_U64(gtt_crc32(0x12345678u, NULL, 0), 0x12345678u);
}

static void test_byte_order_stability(void) {
    /* Reflected CRC: single zero byte is 0xD202EF8D. */
    static const unsigned char zero[1] = {0};
    CHECK_EQ_U64(gtt_crc32(0, zero, 1), 0xD202EF8Du);
}

TEST_MAIN_BEGIN()
RUN(test_known_vectors);
RUN(test_incremental_matches_one_shot);
RUN(test_null_and_zero_length);
RUN(test_byte_order_stability);
TEST_MAIN_END()
