/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* Byte-range windows: the mechanism behind "read the station straight out of
 * the OBB" and "rebuild without extracting it first". */

#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_mem.h"
#include "gtt/gtt_window.h"
#include "gtt_test.h"

static void fill(unsigned char *buf, size_t n, unsigned seed) {
    size_t i;
    for (i = 0; i < n; i++) {
        buf[i] = (unsigned char)((i * 13u + seed) & 0xFF);
    }
}

static void test_read_and_seek(void) {
    unsigned char raw[1024];
    unsigned char got[128];
    gtt_stream *mem = NULL;
    gtt_stream *win = NULL;
    gtt_error err;
    size_t n = 0;
    int64_t size = -1;
    int64_t pos = -1;

    fill(raw, sizeof(raw), 7);
    gtt_error_clear(&err);
    CHECK(gtt_mem_stream_new(&mem, &err) == GTT_OK);
    CHECK(gtt_stream_write_all(mem, raw, sizeof(raw), &err) == GTT_OK);
    CHECK(gtt_stream_seek(mem, 0, GTT_SEEK_SET) == GTT_OK);

    CHECK(gtt_stream_window_open(mem, 100, 200, &win, &err) == GTT_OK);
    CHECK(gtt_stream_size(win, &size) == GTT_OK);
    CHECK_EQ_U64(size, 200);
    CHECK(gtt_stream_tell(win, &pos) == GTT_OK);
    CHECK_EQ_U64(pos, 0);

    CHECK(gtt_stream_read(win, got, sizeof(got), &n) == GTT_OK);
    CHECK_EQ_U64(n, sizeof(got));
    CHECK(memcmp(got, raw + 100, sizeof(got)) == 0);

    /* Seeking is relative to the window, not to the base stream. */
    CHECK(gtt_stream_seek(win, 50, GTT_SEEK_SET) == GTT_OK);
    CHECK(gtt_stream_read(win, got, 16, &n) == GTT_OK);
    CHECK_EQ_U64(n, 16);
    CHECK(memcmp(got, raw + 150, 16) == 0);
    CHECK(gtt_stream_seek(win, -8, GTT_SEEK_CUR) == GTT_OK);
    CHECK(gtt_stream_read(win, got, 8, &n) == GTT_OK);
    CHECK(memcmp(got, raw + 158, 8) == 0);

    /* Reads stop at the window end, even when the base has more data. */
    CHECK(gtt_stream_seek(win, 190, GTT_SEEK_SET) == GTT_OK);
    CHECK(gtt_stream_read(win, got, sizeof(got), &n) == GTT_OK);
    CHECK_EQ_U64(n, 10);
    CHECK(memcmp(got, raw + 290, 10) == 0);
    CHECK(gtt_stream_read(win, got, sizeof(got), &n) == GTT_OK);
    CHECK_EQ_U64(n, 0);

    CHECK(gtt_stream_seek(win, -300, GTT_SEEK_CUR) == GTT_ERR_RANGE);
    CHECK(gtt_stream_seek(win, 0, GTT_SEEK_END) == GTT_OK);
    CHECK(gtt_stream_tell(win, &pos) == GTT_OK);
    CHECK_EQ_U64(pos, 200);

    gtt_stream_close(win);
    gtt_stream_close(mem);
}

static void test_bounds_are_checked(void) {
    unsigned char raw[64];
    gtt_stream *mem = NULL;
    gtt_stream *win = NULL;
    gtt_error err;

    fill(raw, sizeof(raw), 3);
    gtt_error_clear(&err);
    CHECK(gtt_mem_stream_new(&mem, &err) == GTT_OK);
    CHECK(gtt_stream_write_all(mem, raw, sizeof(raw), &err) == GTT_OK);

    /* Past the end, and wrapping around it, must both be refused. */
    CHECK(gtt_stream_window_open(mem, 32, 64, &win, &err) == GTT_ERR_RANGE);
    CHECK(win == NULL);
    CHECK(gtt_stream_window_open(mem, 65, 0, &win, &err) == GTT_ERR_RANGE);
    CHECK(gtt_stream_window_open(mem, 0, UINT64_MAX, &win, &err) ==
          GTT_ERR_RANGE);
    CHECK(gtt_stream_window_open(NULL, 0, 1, &win, &err) ==
          GTT_ERR_INVALID_ARGUMENT);
    CHECK(gtt_stream_window_open(mem, 0, 1, NULL, &err) ==
          GTT_ERR_INVALID_ARGUMENT);

    /* A zero-length window is legal and reads nothing. */
    CHECK(gtt_stream_window_open(mem, 64, 0, &win, &err) == GTT_OK);
    {
        unsigned char byte;
        size_t n = 1;
        CHECK(gtt_stream_read(win, &byte, 1, &n) == GTT_OK);
        CHECK_EQ_U64(n, 0);
    }
    gtt_stream_close(win);
    gtt_stream_close(mem);
}

TEST_MAIN_BEGIN()
RUN(test_read_and_seek);
RUN(test_bounds_are_checked);
TEST_MAIN_END()
