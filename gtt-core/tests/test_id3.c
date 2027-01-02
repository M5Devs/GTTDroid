/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * ID3 handling: scan/strip of synthetic MP3s, packer integration (the game
 * must receive bare frames) and slot-preserving rebuilds.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_file.h"
#include "gtt/gtt_id3.h"
#include "gtt/gtt_mem.h"
#include "gtt/gtt_osw.h"
#include "gtt_internal.h"
#include "gtt_test.h"
#include "support/mp3_stub.h"
#include "support/zip_builder.h"

#define FRAME_BYTES 256u
#define ID3V2_BODY 3000u /* > the packer's 4 KiB probe window */

typedef struct log_counter {
    int warnings;
    int infos;
    int errors;
} log_counter;

static void count_log(void *user, gtt_log_level level, const char *message) {
    log_counter *c = (log_counter *)user;
    (void)message;
    if (level == GTT_LOG_WARNING) {
        c->warnings++;
    } else if (level == GTT_LOG_INFO) {
        c->infos++;
    } else if (level == GTT_LOG_ERROR) {
        c->errors++;
    }
}

static size_t make_frames(unsigned char *buf, size_t len, unsigned char seed) {
    (void)seed;
    return gtt_test_mp3_frames(buf, len, 1);
}

static size_t put_id3v2(unsigned char *buf, unsigned body_size, int footer) {
    memset(buf, 0, 10u + body_size);
    memcpy(buf, "ID3", 3);
    buf[3] = 3;
    buf[4] = 0;
    buf[5] = footer ? 0x10 : 0x00;
    buf[6] = (unsigned char)((body_size >> 21) & 0x7F);
    buf[7] = (unsigned char)((body_size >> 14) & 0x7F);
    buf[8] = (unsigned char)((body_size >> 7) & 0x7F);
    buf[9] = (unsigned char)(body_size & 0x7F);
    return 10u + body_size;
}

/* Builds ID3v2 + frames + ID3v1 into buf; returns the total size. */
static size_t make_tagged_mp3(unsigned char *buf, unsigned char seed) {
    size_t pos = put_id3v2(buf, ID3V2_BODY, 0);
    pos += make_frames(buf + pos, FRAME_BYTES, seed);
    memset(buf + pos, 0, 128);
    memcpy(buf + pos, "TAG", 3);
    memcpy(buf + pos + 3, "Hello", 5);
    return pos + 128;
}

static void write_rel(const char *dir, const char *rel, const void *data,
                      size_t len) {
    char path[1024];
    gtt_error err;
    gtt_error_clear(&err);
    snprintf(path, sizeof(path), "%s/%s", dir, rel);
    CHECK(gtt_mkdir_parents(path, &err) == GTT_OK);
    CHECK(test_write_file(path, data, len) == 0);
}

static void test_id3_scan_strip(void) {
    const char *dir = test_tmpdir();
    char path[700];
    unsigned char *file;
    unsigned char *want;
    size_t file_len;
    gtt_id3_range range;
    gtt_stream *in = NULL;
    gtt_stream *out = NULL;
    gtt_error err;
    const uint8_t *data;
    size_t data_len = 0;

    gtt_error_clear(&err);
    file = (unsigned char *)malloc(10 + ID3V2_BODY + FRAME_BYTES + 128);
    CHECK(file != NULL);
    if (file == NULL) {
        return;
    }
    file_len = make_tagged_mp3(file, 0x11);
    snprintf(path, sizeof(path), "%s/tagged.mp3", dir);
    CHECK(test_write_file(path, file, file_len) == 0);

    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &in, &err) == GTT_OK);
    CHECK(gtt_id3_scan(in, file_len, &range, &err) == GTT_OK);
    CHECK_EQ_U64(range.has_v2, 1);
    CHECK_EQ_U64(range.has_v1, 1);
    CHECK_EQ_U64(range.leading_bytes, 10 + ID3V2_BODY);
    CHECK_EQ_U64(range.trailing_bytes, 128);
    CHECK_EQ_U64(range.audio_offset, 10 + ID3V2_BODY);
    CHECK_EQ_U64(range.audio_size, FRAME_BYTES);

    /* The stripped payload must start on the frame sync, not on "ID3". */
    want = file + 10 + ID3V2_BODY;
    CHECK(gtt_mem_stream_new(&out, &err) == GTT_OK);
    {
        uint8_t buf64[64];
        CHECK(gtt_id3_copy_audio(in, out, &range, buf64, sizeof(buf64), &err) ==
              GTT_OK);
    }
    data = gtt_mem_stream_data(out, &data_len);
    CHECK_EQ_U64(data_len, FRAME_BYTES);
    CHECK(data != NULL && data[0] == 0xFF && data[1] == 0xFB);
    CHECK(data != NULL && memcmp(data, want, FRAME_BYTES) == 0);

    gtt_stream_close(out);
    gtt_stream_close(in);
    free(file);
    test_rmrf(dir);
}

static void test_id3_scan_edges(void) {
    const char *dir = test_tmpdir();
    char path[700];
    unsigned char *buf;
    size_t len;
    gtt_id3_range range;
    gtt_stream *in = NULL;
    gtt_error err;

    gtt_error_clear(&err);

    /* ID3v2 with the footer flag: header + body + footer are skipped. */
    buf = (unsigned char *)malloc(10 + 64 + 10 + FRAME_BYTES + 227 + 128);
    CHECK(buf != NULL);
    if (buf == NULL) {
        return;
    }
    len = put_id3v2(buf, 64, 1);
    len += 10; /* footer */
    len += make_frames(buf + len, FRAME_BYTES, 0x22);
    snprintf(path, sizeof(path), "%s/footer.mp3", dir);
    CHECK(test_write_file(path, buf, len) == 0);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &in, &err) == GTT_OK);
    CHECK(gtt_id3_scan(in, len, &range, &err) == GTT_OK);
    CHECK_EQ_U64(range.leading_bytes, 10 + 64 + 10);
    CHECK_EQ_U64(range.audio_size, FRAME_BYTES);
    gtt_stream_close(in);

    /* TAG+ sits in front of the ID3v1 trailer. */
    {
        size_t pos = make_frames(buf, FRAME_BYTES, 0x33);
        memset(buf + pos, 0, 227 + 128);
        memcpy(buf + pos, "TAG+", 4);
        memcpy(buf + pos + 227, "TAG", 3);
        len = pos + 227 + 128;
        snprintf(path, sizeof(path), "%s/tagplus.mp3", dir);
        CHECK(test_write_file(path, buf, len) == 0);
        CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &in, &err) == GTT_OK);
        CHECK(gtt_id3_scan(in, len, &range, &err) == GTT_OK);
        CHECK_EQ_U64(range.trailing_bytes, 227 + 128);
        CHECK_EQ_U64(range.audio_size, FRAME_BYTES);
        gtt_stream_close(in);
    }

    /* A non-synchsafe size byte is rejected as malformed. */
    len = put_id3v2(buf, 64, 0);
    buf[7] = 0x80;
    len += make_frames(buf + len, FRAME_BYTES, 0x44);
    snprintf(path, sizeof(path), "%s/bad.mp3", dir);
    CHECK(test_write_file(path, buf, len) == 0);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &in, &err) == GTT_OK);
    CHECK(gtt_id3_scan(in, len, &range, &err) == GTT_ERR_FORMAT);
    CHECK(err.message[0] != '\0');
    gtt_stream_close(in);

    /* A tag that claims more bytes than the file is malformed too. */
    len = put_id3v2(buf, 0, 0);
    buf[6] = 0x7F; /* ~2 MB claimed, far beyond the file */
    len += make_frames(buf + len, FRAME_BYTES, 0x55);
    snprintf(path, sizeof(path), "%s/over.mp3", dir);
    CHECK(test_write_file(path, buf, len) == 0);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &in, &err) == GTT_OK);
    CHECK(gtt_id3_scan(in, len, &range, &err) == GTT_ERR_FORMAT);
    gtt_stream_close(in);

    /* Nothing but tags: no audio payload left. */
    len = put_id3v2(buf, 16, 0);
    memset(buf + len, 0, 128);
    memcpy(buf + len, "TAG", 3);
    len += 128;
    snprintf(path, sizeof(path), "%s/onlytags.mp3", dir);
    CHECK(test_write_file(path, buf, len) == 0);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &in, &err) == GTT_OK);
    CHECK(gtt_id3_scan(in, len, &range, &err) == GTT_ERR_FORMAT);
    gtt_stream_close(in);

    free(buf);
    test_rmrf(dir);
}

static void test_pack_strips_tags(void) {
    const char *dir = test_tmpdir();
    char src[700];
    char osw_path[700];
    char idx_path[700];
    unsigned char *mp3;
    size_t mp3_len;
    unsigned char *out;
    size_t out_len = 0;
    gtt_stream *osw_s = NULL;
    gtt_stream *idx_s = NULL;
    gtt_osw_pack_options opts;
    gtt_error err;
    log_counter counter;
    unsigned char frame[FRAME_BYTES];

    gtt_error_clear(&err);
    memset(&counter, 0, sizeof(counter));
    snprintf(src, sizeof(src), "%s/src", dir);
    snprintf(osw_path, sizeof(osw_path), "%s/track.osw", dir);
    snprintf(idx_path, sizeof(idx_path), "%s/track.osw.idx", dir);

    mp3 = (unsigned char *)malloc(10 + ID3V2_BODY + FRAME_BYTES + 128);
    CHECK(mp3 != NULL);
    if (mp3 == NULL) {
        return;
    }
    mp3_len = make_tagged_mp3(mp3, 0x66);
    make_frames(frame, sizeof(frame), 0x66);
    write_rel(src, "track_wegz.mp3", mp3, mp3_len);

    gtt_osw_pack_options_init(&opts);
    opts.game_file_filter = 0;
    opts.log = count_log;
    opts.log_user = &counter;
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_WRITE_TRUNCATE, &osw_s,
                               &err) == GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_WRITE_TRUNCATE, &idx_s,
                               &err) == GTT_OK);
    CHECK(gtt_osw_pack_dir(src, osw_s, idx_s, &opts, &err) == GTT_OK);
    gtt_stream_close(idx_s);
    gtt_stream_close(osw_s);

    /* The archive holds the bare frames, so no tag warnings are emitted. */
    CHECK_EQ_U64(test_file_size(osw_path), FRAME_BYTES);
    CHECK_EQ_U64(counter.warnings, 0);
    CHECK(counter.infos >= 1);
    out = test_read_file(osw_path, &out_len);
    CHECK(out != NULL && out_len == FRAME_BYTES);
    CHECK(out != NULL && memcmp(out, frame, FRAME_BYTES) == 0);
    free(out);

    /* With stripping disabled the whole file is kept and flagged. */
    memset(&counter, 0, sizeof(counter));
    gtt_osw_pack_options_init(&opts);
    opts.game_file_filter = 0;
    opts.strip_id3 = 0;
    opts.log = count_log;
    opts.log_user = &counter;
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_WRITE_TRUNCATE, &osw_s,
                               &err) == GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_WRITE_TRUNCATE, &idx_s,
                               &err) == GTT_OK);
    CHECK(gtt_osw_pack_dir(src, osw_s, idx_s, &opts, &err) == GTT_OK);
    gtt_stream_close(idx_s);
    gtt_stream_close(osw_s);
    CHECK_EQ_U64(test_file_size(osw_path), mp3_len);
    CHECK(counter.warnings >= 1);

    free(mp3);
    test_rmrf(dir);
}

static void test_rebuild_slots(void) {
    const char *dir = test_tmpdir();
    char src[700];
    char tracks[700];
    char osw_path[700];
    char idx_path[700];
    char out_path[700];
    char out_idx_path[700];
    unsigned char *big;
    unsigned char *small;
    unsigned char *a;
    unsigned char *b;
    unsigned char want_a[FRAME_BYTES + 8];
    unsigned char want_b[FRAME_BYTES + 8];
    size_t big_len = 900u * 1024u;
    size_t small_len = 44 + 512;
    size_t a_len;
    size_t b_len;
    gtt_stream *s = NULL;
    gtt_osw_pack_options popts;
    gtt_osw_rebuild_options ropts;
    gtt_osw *osw = NULL;
    gtt_error err;
    uint32_t replaced = 0;

    gtt_error_clear(&err);
    snprintf(src, sizeof(src), "%s/src", dir);
    snprintf(tracks, sizeof(tracks), "%s/tracks", dir);
    snprintf(osw_path, sizeof(osw_path), "%s/orig.osw", dir);
    snprintf(idx_path, sizeof(idx_path), "%s/orig.osw.idx", dir);
    snprintf(out_path, sizeof(out_path), "%s/new.osw", dir);
    snprintf(out_idx_path, sizeof(out_idx_path), "%s/new.osw.idx", dir);

    /* Original station: two large music slots and one small DJ jingle. */
    big = (unsigned char *)malloc(big_len);
    small = (unsigned char *)malloc(small_len);
    CHECK(big != NULL && small != NULL);
    if (big == NULL || small == NULL) {
        return;
    }
    make_frames(big, big_len, 0x01);
    memset(small, 0, small_len);
    memcpy(small, "RIFF", 4);
    memcpy(small + 8, "WAVE", 4);
    memcpy(small + 12, "fmt ", 4);
    for (size_t i = 0; i < 512; i++) {
        small[44 + i] = (unsigned char)(i & 0xFF);
    }
    write_rel(src, "track_a.mp3", big, big_len);
    write_rel(src, "track_b.mp3", big, big_len);
    write_rel(src, "sound_dj.wav", small, small_len);

    gtt_osw_pack_options_init(&popts);
    popts.game_file_filter = 0;
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_WRITE_TRUNCATE, &s, &err) ==
          GTT_OK);
    {
        gtt_stream *idx = NULL;
        CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_WRITE_TRUNCATE, &idx,
                                   &err) == GTT_OK);
        CHECK(gtt_osw_pack_dir(src, s, idx, &popts, &err) == GTT_OK);
        gtt_stream_close(idx);
    }
    gtt_stream_close(s);

    /* Two replacement tracks with ID3 tags, named so they sort a then b. */
    a = (unsigned char *)malloc(10 + 100 + FRAME_BYTES + 128);
    b = (unsigned char *)malloc(10 + 100 + FRAME_BYTES + 128);
    CHECK(a != NULL && b != NULL);
    if (a == NULL || b == NULL) {
        return;
    }
    {
        size_t pos = put_id3v2(a, 100, 0);
        pos += make_frames(a + pos, FRAME_BYTES, 0xAA);
        memset(a + pos, 0, 128);
        memcpy(a + pos, "TAG", 3);
        a_len = pos + 128;
        pos = put_id3v2(b, 100, 0);
        pos += make_frames(b + pos, FRAME_BYTES, 0xBB);
        memset(b + pos, 0, 128);
        memcpy(b + pos, "TAG", 3);
        b_len = pos + 128;
    }
    write_rel(tracks, "01_wEGZ.mp3", a, a_len);
    write_rel(tracks, "02_marwan.mp3", b, b_len);
    make_frames(want_a, FRAME_BYTES, 0xAA);
    make_frames(want_b, FRAME_BYTES, 0xBB);

    {
        gtt_stream *osw_in = NULL;
        gtt_stream *idx_in = NULL;
        gtt_stream *out = NULL;
        gtt_stream *out_idx = NULL;
        CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_in, &err) ==
              GTT_OK);
        CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_in, &err) ==
              GTT_OK);
        CHECK(gtt_osw_open(osw_in, idx_in, &osw, &err) == GTT_OK);
        CHECK(gtt_file_stream_open(out_path, GTT_OPEN_WRITE_TRUNCATE, &out,
                                   &err) == GTT_OK);
        CHECK(gtt_file_stream_open(out_idx_path, GTT_OPEN_WRITE_TRUNCATE,
                                   &out_idx, &err) == GTT_OK);
        gtt_osw_rebuild_options_init(&ropts);
    /* Synthetic frames only exercise the container. */
    ropts.match_slot_audio = 0;
        CHECK(gtt_osw_rebuild(osw, tracks, out, out_idx, &ropts, &replaced,
                              &err) == GTT_OK);
        CHECK_EQ_U64(replaced, 2);
        gtt_stream_close(out_idx);
        gtt_stream_close(out);
        gtt_osw_close(osw);
        gtt_stream_close(idx_in);
        gtt_stream_close(osw_in);
    }

    /* Entry count and names survive; the DJ jingle is byte identical. */
    {
        gtt_stream *osw_in = NULL;
        gtt_stream *idx_in = NULL;
        gtt_stream *mem = NULL;
        const gtt_osw_entry *entry;
        const uint8_t *data;
        size_t data_len = 0;

        CHECK(gtt_file_stream_open(out_path, GTT_OPEN_READ, &osw_in, &err) ==
              GTT_OK);
        CHECK(gtt_file_stream_open(out_idx_path, GTT_OPEN_READ, &idx_in,
                                   &err) == GTT_OK);
        CHECK(gtt_osw_open(osw_in, idx_in, &osw, &err) == GTT_OK);
        CHECK_EQ_U64(gtt_osw_count(osw), 3);
        CHECK_EQ_U64(gtt_osw_declared_count(osw), 3);

        entry = gtt_osw_find(osw, "sound_dj.wav");
        CHECK(entry != NULL);
        if (entry != NULL) {
            CHECK_EQ_U64(entry->size, small_len);
            CHECK(gtt_mem_stream_new(&mem, &err) == GTT_OK);
            CHECK(gtt_osw_extract(osw, entry, mem, &err) == GTT_OK);
            data = gtt_mem_stream_data(mem, &data_len);
            CHECK(data_len == small_len);
            CHECK(data != NULL && memcmp(data, small, small_len) == 0);
            gtt_stream_close(mem);
        }

        entry = gtt_osw_find(osw, "track_a.mp3");
        CHECK(entry != NULL);
        if (entry != NULL) {
            CHECK_EQ_U64(entry->size, FRAME_BYTES);
            CHECK(gtt_mem_stream_new(&mem, &err) == GTT_OK);
            CHECK(gtt_osw_extract(osw, entry, mem, &err) == GTT_OK);
            data = gtt_mem_stream_data(mem, &data_len);
            CHECK(data_len == FRAME_BYTES);
            CHECK(data != NULL && memcmp(data, want_a, FRAME_BYTES) == 0);
            gtt_stream_close(mem);
        }

        entry = gtt_osw_find(osw, "track_b.mp3");
        CHECK(entry != NULL);
        if (entry != NULL) {
            CHECK(gtt_mem_stream_new(&mem, &err) == GTT_OK);
            CHECK(gtt_osw_extract(osw, entry, mem, &err) == GTT_OK);
            data = gtt_mem_stream_data(mem, &data_len);
            CHECK(data != NULL && memcmp(data, want_b, FRAME_BYTES) == 0);
            gtt_stream_close(mem);
        }

        gtt_osw_close(osw);
        gtt_stream_close(idx_in);
        gtt_stream_close(osw_in);
    }

    /* A missing track folder is reported, not crashed on. */
    CHECK(gtt_osw_rebuild(NULL, tracks, NULL, NULL, &ropts, NULL, &err) ==
          GTT_ERR_INVALID_ARGUMENT);

    free(a);
    free(b);
    free(big);
    free(small);
    test_rmrf(dir);
}

static void test_rebuild_from_obb_zip(void) {
    const char *dir = test_tmpdir();
    char zip_path[700];
    char tracks[700];
    char out_path[700];
    char out_idx_path[700];
    unsigned char big1[4096];
    unsigned char big2[4096];
    unsigned char jingle[160];
    unsigned char track[FRAME_BYTES];
    zb_entry entries[3];
    gtt_stream *in = NULL;
    gtt_stream *out = NULL;
    gtt_stream *out_idx = NULL;
    gtt_osw *osw = NULL;
    gtt_osw_rebuild_options ropts;
    gtt_error err;
    uint32_t replaced = 0;

    gtt_error_clear(&err);
    snprintf(zip_path, sizeof(zip_path), "%s/OBB_MH.osw", dir);
    snprintf(tracks, sizeof(tracks), "%s/tracks", dir);
    snprintf(out_path, sizeof(out_path), "%s/MH.osw", dir);
    snprintf(out_idx_path, sizeof(out_idx_path), "%s/MH.osw.idx", dir);

    make_frames(big1, sizeof(big1), 0x01);
    make_frames(big2, sizeof(big2), 0x02);
    memset(jingle, 0x5A, sizeof(jingle));
    make_frames(track, sizeof(track), 0x99);

    /* A vanilla station as shipped inside main.*.obb: STORE ZIP, no .idx. */
    entries[0] = (zb_entry){"music_1.mp3", big1, sizeof(big1), 0, 0, 0};
    entries[1] = (zb_entry){"sound_dj_1.mp3", jingle, sizeof(jingle), 0, 0, 0};
    entries[2] = (zb_entry){"music_2.mp3", big2, sizeof(big2), 0, 0, 0};
    CHECK(zb_write(zip_path, entries, 3, NULL, 0, NULL) == 0);

    write_rel(tracks, "song.mp3", track, sizeof(track));

    CHECK(gtt_file_stream_open(zip_path, GTT_OPEN_READ, &in, &err) == GTT_OK);
    CHECK(gtt_osw_open_zip(in, &osw, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_osw_count(osw), 3);
    CHECK(gtt_osw_find(osw, "sound_dj_1.mp3") != NULL);

    CHECK(gtt_file_stream_open(out_path, GTT_OPEN_WRITE_TRUNCATE, &out, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(out_idx_path, GTT_OPEN_WRITE_TRUNCATE, &out_idx,
                               &err) == GTT_OK);
    gtt_osw_rebuild_options_init(&ropts);
    /* Synthetic frames only exercise the container. */
    ropts.match_slot_audio = 0;
    ropts.replace_min_size = 2048; /* both 4 KiB music slots, not the jingle */
    CHECK(gtt_osw_rebuild(osw, tracks, out, out_idx, &ropts, &replaced,
                          &err) == GTT_OK);
    CHECK_EQ_U64(replaced, 2);
    gtt_stream_close(out_idx);
    gtt_stream_close(out);
    gtt_osw_close(osw);
    gtt_stream_close(in);

    /* The rebuilt archive is readable through its new .idx. */
    CHECK(gtt_file_stream_open(out_path, GTT_OPEN_READ, &in, &err) == GTT_OK);
    {
        gtt_stream *idx = NULL;
        CHECK(gtt_file_stream_open(out_idx_path, GTT_OPEN_READ, &idx, &err) ==
              GTT_OK);
        CHECK(gtt_osw_open(in, idx, &osw, &err) == GTT_OK);
        CHECK_EQ_U64(gtt_osw_layout_of(osw), GTT_OSW_LAYOUT_CONCATENATED);
        CHECK_EQ_U64(gtt_osw_count(osw), 3);
        CHECK(gtt_osw_find(osw, "music_1.mp3") != NULL);
        CHECK(gtt_osw_find(osw, "sound_dj_1.mp3") != NULL);
        CHECK(gtt_osw_find(osw, "music_2.mp3") != NULL);
        gtt_osw_close(osw);
        gtt_stream_close(idx);
    }
    gtt_stream_close(in);
    test_rmrf(dir);
}

TEST_MAIN_BEGIN()
RUN(test_id3_scan_strip);
RUN(test_id3_scan_edges);
RUN(test_pack_strips_tags);
RUN(test_rebuild_slots);
RUN(test_rebuild_from_obb_zip);
TEST_MAIN_END()
