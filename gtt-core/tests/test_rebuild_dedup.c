/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Rebuild sizing: a station has 10-20 music slots, but the user may supply a
 * single 53 MB compilation. Each unique track must be written once, the other
 * slots must point at the same bytes, the dry-run estimate must match the real
 * output exactly, and the whole thing must work straight from an OBB window
 * without extracting the .osw to a temporary file.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_file.h"
#include "gtt/gtt_mem.h"
#include "gtt/gtt_osw.h"
#include "gtt/gtt_window.h"
#include "gtt/gtt_zip.h"
#include "gtt_test.h"
#include "support/mp3_stub.h"
#include "support/zip_builder.h"

#define SLOTS 10u
#define SLOT_BYTES (1024u * 1024u)
#define TRACK_FRAMES 4096u
#define JINGLE_BYTES 512u

/* Consecutive frames: the probe needs a matching successor to accept a sync. */
static size_t make_frames(unsigned char *buf, size_t len, unsigned char seed) {
    (void)seed;
    return gtt_test_mp3_frames(buf, len, 1);
}

static void write_rel(const char *dir, const char *name,
                      const unsigned char *data, size_t size) {
    char path[1024];
    gtt_error err;
    gtt_error_clear(&err);
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    CHECK(gtt_mkdir_parents(path, &err) == GTT_OK);
    CHECK(test_write_file(path, data, size) == 0);
}

/* A station whose music slots are all large and whose jingle is small. */
static int build_station(const char *osw_path, const char *idx_path,
                         const char *jingle, size_t jingle_len) {
    const char *dir = test_tmpdir();
    char src[700];
    unsigned char *blob = NULL;
    gtt_stream *osw = NULL;
    gtt_stream *idx = NULL;
    gtt_osw_pack_options opts;
    gtt_error err;
    int ok = 0;
    unsigned i;

    gtt_error_clear(&err);
    snprintf(src, sizeof(src), "%s/src", dir);
    blob = (unsigned char *)malloc(SLOT_BYTES);
    if (blob == NULL) {
        return 0;
    }
    make_frames(blob, SLOT_BYTES, 0x11);
    for (i = 0; i < SLOTS; i++) {
        char name[32];
        snprintf(name, sizeof(name), "music_%02u.mp3", i + 1);
        write_rel(src, name, blob, SLOT_BYTES);
    }
    write_rel(src, "sound_dj_1.wav", (const unsigned char *)jingle, jingle_len);

    gtt_osw_pack_options_init(&opts);
    opts.game_file_filter = 0;
    if (gtt_file_stream_open(osw_path, GTT_OPEN_WRITE_TRUNCATE, &osw, &err) ==
            GTT_OK &&
        gtt_file_stream_open(idx_path, GTT_OPEN_WRITE_TRUNCATE, &idx, &err) ==
            GTT_OK &&
        gtt_osw_pack_dir(src, osw, idx, &opts, &err) == GTT_OK) {
        ok = 1;
    }
    if (idx != NULL) {
        gtt_stream_close(idx);
    }
    if (osw != NULL) {
        gtt_stream_close(osw);
    }
    free(blob);
    test_rmrf(dir);
    return ok;
}

static void test_single_track_is_written_once(void) {
    const char *dir = test_tmpdir();
    char src[700];
    char tracks[700];
    char osw_path[700];
    char idx_path[700];
    char out_path[700];
    char out_idx_path[700];
    unsigned char jingle[JINGLE_BYTES];
    unsigned char *tagged = NULL;
    size_t tagged_len;
    gtt_osw_rebuild_options ropts;
    gtt_osw_rebuild_estimate est;
    gtt_osw *osw = NULL;
    gtt_stream *osw_in = NULL;
    gtt_stream *idx_in = NULL;
    gtt_stream *out = NULL;
    gtt_stream *out_idx = NULL;
    gtt_error err;
    uint32_t replaced = 0;
    uint64_t expect_osw;
    size_t i;

    gtt_error_clear(&err);
    snprintf(src, sizeof(src), "%s/src", dir);
    snprintf(tracks, sizeof(tracks), "%s/tracks", dir);
    snprintf(osw_path, sizeof(osw_path), "%s/MH.osw", dir);
    snprintf(idx_path, sizeof(idx_path), "%s/MH.osw.idx", dir);
    snprintf(out_path, sizeof(out_path), "%s/new.osw", dir);
    snprintf(out_idx_path, sizeof(out_idx_path), "%s/new.osw.idx", dir);

    memset(jingle, 0, sizeof(jingle));
    memcpy(jingle, "RIFF", 4);
    memcpy(jingle + 8, "WAVE", 4);
    CHECK(build_station(osw_path, idx_path, (const char *)jingle,
                        sizeof(jingle)));

    /* One tagged compilation: 100 bytes of ID3v2, frames, 128 bytes ID3v1. */
    tagged_len = 10 + 100 + TRACK_FRAMES + 128;
    tagged = (unsigned char *)malloc(tagged_len);
    CHECK(tagged != NULL);
    if (tagged == NULL) {
        test_rmrf(dir);
        return;
    }
    memset(tagged, 0, 10 + 100);
    memcpy(tagged, "ID3", 3);
    tagged[3] = 3;
    tagged[6] = 0;
    tagged[7] = 0;
    tagged[8] = (unsigned char)(100 >> 7);
    tagged[9] = (unsigned char)(100 & 0x7F);
    make_frames(tagged + 110, TRACK_FRAMES, 0x5A);
    memset(tagged + 110 + TRACK_FRAMES, 0, 128);
    memcpy(tagged + 110 + TRACK_FRAMES, "TAG", 3);
    write_rel(tracks, "01 compilation.mp3", tagged, tagged_len);

    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_in, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_in, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open(osw_in, idx_in, &osw, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_osw_count(osw), SLOTS + 1);

    /* The estimate is exact and does not duplicate the track. */
    gtt_osw_rebuild_options_init(&ropts);
    /* Synthetic frames only exercise the container. */
    ropts.match_slot_audio = 0;
    CHECK(gtt_osw_rebuild_estimate_bytes(osw, tracks, &ropts, &est, &err) ==
          GTT_OK);
    CHECK_EQ_U64(est.replaced, SLOTS);
    CHECK_EQ_U64(est.entries, SLOTS + 1);
    expect_osw = TRACK_FRAMES + sizeof(jingle);
    CHECK_EQ_U64(est.osw_bytes, expect_osw);
    CHECK(est.fits_index);

    CHECK(gtt_file_stream_open(out_path, GTT_OPEN_WRITE_TRUNCATE, &out,
                               &err) == GTT_OK);
    CHECK(gtt_file_stream_open(out_idx_path, GTT_OPEN_WRITE_TRUNCATE, &out_idx,
                               &err) == GTT_OK);
    CHECK(gtt_osw_rebuild(osw, tracks, out, out_idx, &ropts, &replaced,
                          &err) == GTT_OK);
    CHECK_EQ_U64(replaced, SLOTS);
    gtt_stream_close(out_idx);
    gtt_stream_close(out);
    gtt_osw_close(osw);
    gtt_stream_close(idx_in);
    gtt_stream_close(osw_in);

    /* ~1x the track, not 10x: 10 MB of slots become 4 KB + the jingle. */
    CHECK_EQ_U64(test_file_size(out_path), expect_osw);
    CHECK_EQ_U64(test_file_size(out_idx_path), est.idx_bytes);

    /* Every music slot points at the same payload; the jingle is untouched. */
    {
        gtt_stream *a = NULL;
        gtt_stream *b = NULL;
        gtt_osw *rebuilt = NULL;
        uint64_t shared_offset = UINT64_MAX;
        uint32_t shared_size = 0;
        int jingle_ok = 0;

        CHECK(gtt_file_stream_open(out_path, GTT_OPEN_READ, &a, &err) ==
              GTT_OK);
        CHECK(gtt_file_stream_open(out_idx_path, GTT_OPEN_READ, &b, &err) ==
              GTT_OK);
        CHECK(gtt_osw_open(a, b, &rebuilt, &err) == GTT_OK);
        CHECK_EQ_U64(gtt_osw_count(rebuilt), SLOTS + 1);
        for (i = 0; i < gtt_osw_count(rebuilt); i++) {
            const gtt_osw_entry *entry = gtt_osw_entry_at(rebuilt, i);
            CHECK(entry != NULL);
            if (entry == NULL) {
                continue;
            }
            /* Offsets and sizes must stay inside the rebuilt .osw. */
            CHECK(entry->offset + entry->size <= expect_osw);
            if (entry->size == sizeof(jingle)) {
                gtt_stream *mem = NULL;
                const unsigned char *data = NULL;
                size_t len = 0;
                CHECK(gtt_mem_stream_new(&mem, &err) == GTT_OK);
                CHECK(gtt_osw_extract(rebuilt, entry, mem, &err) == GTT_OK);
                data = gtt_mem_stream_data(mem, &len);
                jingle_ok = len == sizeof(jingle) &&
                            memcmp(data, jingle, len) == 0;
                gtt_stream_close(mem);
            } else {
                if (shared_offset == UINT64_MAX) {
                    shared_offset = entry->offset;
                    shared_size = entry->size;
                }
                CHECK_EQ_U64(entry->offset, shared_offset);
                CHECK_EQ_U64(entry->size, shared_size);
                CHECK_EQ_U64(entry->size, TRACK_FRAMES);
            }
        }
        CHECK(jingle_ok);
        CHECK_EQ_U64(shared_size, TRACK_FRAMES);
        gtt_osw_close(rebuilt);
        gtt_stream_close(b);
        gtt_stream_close(a);
    }

    /* With dedupe off the old behaviour comes back, for comparison. */
    {
        gtt_stream *in_a = NULL;
        gtt_stream *in_b = NULL;
        gtt_stream *plain = NULL;
        gtt_stream *plain_idx = NULL;
        gtt_osw *source = NULL;
        gtt_osw_rebuild_estimate big;

        CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &in_a, &err) ==
              GTT_OK);
        CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &in_b, &err) ==
              GTT_OK);
        CHECK(gtt_osw_open(in_a, in_b, &source, &err) == GTT_OK);
        gtt_osw_rebuild_options_init(&ropts);
    /* Synthetic frames only exercise the container. */
    ropts.match_slot_audio = 0;
        ropts.dedupe_tracks = 0;
        CHECK(gtt_osw_rebuild_estimate_bytes(source, tracks, &ropts, &big,
                                             &err) == GTT_OK);
        CHECK_EQ_U64(big.osw_bytes, (uint64_t)TRACK_FRAMES * SLOTS +
                                        sizeof(jingle));
        CHECK(big.osw_bytes > 5u * est.osw_bytes);
        gtt_osw_close(source);
        gtt_stream_close(in_b);
        gtt_stream_close(in_a);
        (void)plain;
        (void)plain_idx;
    }

    free(tagged);
    test_rmrf(dir);
}

static void test_estimate_errors(void) {
    const char *dir = test_tmpdir();
    char osw_path[700];
    char idx_path[700];
    char empty[700];
    unsigned char jingle[JINGLE_BYTES];
    gtt_osw *osw = NULL;
    gtt_stream *a = NULL;
    gtt_stream *b = NULL;
    gtt_osw_rebuild_estimate est;
    gtt_osw_rebuild_options opts;
    gtt_error err;

    gtt_error_clear(&err);
    snprintf(osw_path, sizeof(osw_path), "%s/MH.osw", dir);
    snprintf(idx_path, sizeof(idx_path), "%s/MH.osw.idx", dir);
    snprintf(empty, sizeof(empty), "%s/empty", dir);
    memset(jingle, 0, sizeof(jingle));
    CHECK(build_station(osw_path, idx_path, (const char *)jingle,
                        sizeof(jingle)));
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &a, &err) == GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &b, &err) == GTT_OK);
    CHECK(gtt_osw_open(a, b, &osw, &err) == GTT_OK);

    gtt_osw_rebuild_options_init(&opts);
    CHECK(gtt_osw_rebuild_estimate_bytes(NULL, empty, &opts, &est, &err) ==
          GTT_ERR_INVALID_ARGUMENT);
    CHECK(gtt_osw_rebuild_estimate_bytes(osw, NULL, &opts, &est, &err) ==
          GTT_ERR_INVALID_ARGUMENT);
    CHECK(gtt_osw_rebuild_estimate_bytes(osw, empty, &opts, NULL, &err) ==
          GTT_ERR_INVALID_ARGUMENT);
    CHECK(gtt_mkdir(empty, &err) == GTT_OK);
    /* A folder with no audio is a normal, reportable condition. */
    CHECK(gtt_osw_rebuild_estimate_bytes(osw, empty, &opts, &est, &err) ==
          GTT_ERR_NOT_FOUND);
    CHECK_EQ_U64(est.osw_bytes, 0);

    gtt_osw_close(osw);
    gtt_stream_close(b);
    gtt_stream_close(a);
    test_rmrf(dir);
}

/* Reads the station out of an OBB entry through a window: no temp .osw. */
static void test_rebuild_from_obb_window(void) {
    const char *dir = test_tmpdir();
    char station[700];
    char station_idx[700];
    char obb_path[700];
    char tracks[700];
    char out_path[700];
    char out_idx_path[700];
    unsigned char *inner = NULL;
    unsigned char *track = NULL;
    unsigned char *obb = NULL;
    size_t inner_len = 0;
    size_t track_len = 0;
    size_t obb_len;
    gtt_stream *obb_stream = NULL;
    gtt_stream *window = NULL;
    gtt_stream *out = NULL;
    gtt_stream *out_idx = NULL;
    gtt_zip *zip = NULL;
    gtt_osw *osw = NULL;
    gtt_osw_rebuild_options opts;
    gtt_error err;
    const gtt_zip_entry *entry;
    zb_entry inner_entries[3];
    zb_entry obb_entries[1];
    unsigned char music[SLOT_BYTES];
    unsigned char jingle[JINGLE_BYTES];
    uint32_t replaced = 0;

    gtt_error_clear(&err);
    snprintf(station, sizeof(station), "%s/MH.osw", dir);
    snprintf(station_idx, sizeof(station_idx), "%s/MH.osw.idx", dir);
    snprintf(obb_path, sizeof(obb_path), "%s/main.obb", dir);
    snprintf(tracks, sizeof(tracks), "%s/tracks", dir);
    snprintf(out_path, sizeof(out_path), "%s/out.osw", dir);
    snprintf(out_idx_path, sizeof(out_idx_path), "%s/out.osw.idx", dir);

    /* Vanilla station: a STORE-ZIP .osw with two music slots and a jingle. */
    make_frames(music, sizeof(music), 0x22);
    memset(jingle, 0, sizeof(jingle));
    memcpy(jingle, "RIFF", 4);
    memcpy(jingle + 8, "WAVE", 4);
    inner_entries[0] = (zb_entry){"music_1.mp3", music, sizeof(music), 0, 0, 0};
    inner_entries[1] = (zb_entry){"music_2.mp3", music, sizeof(music), 0, 0, 0};
    inner_entries[2] =
        (zb_entry){"sound_dj_1.mp3", jingle, sizeof(jingle), 0, 0, 0};
    CHECK(zb_write(station, inner_entries, 3, NULL, 0, NULL) == 0);
    (void)station_idx;
    inner = test_read_file(station, &inner_len);
    CHECK(inner != NULL);
    if (inner == NULL) {
        test_rmrf(dir);
        return;
    }

    /* The OBB stores that .osw under a mixed-case path. */
    obb_entries[0] =
        (zb_entry){"Audio/Streams/MH.osw", inner, inner_len, 0, 0, 0};
    CHECK(zb_write(obb_path, obb_entries, 1, NULL, 0, NULL) == 0);
    obb = test_read_file(obb_path, &obb_len);
    CHECK(obb != NULL);

    track_len = 10 + 60 + TRACK_FRAMES + 128;
    track = (unsigned char *)malloc(track_len);
    CHECK(track != NULL);
    if (track == NULL) {
        free(inner);
        free(obb);
        test_rmrf(dir);
        return;
    }
    memset(track, 0, 10 + 60);
    memcpy(track, "ID3", 3);
    track[3] = 3;
    track[8] = (unsigned char)(60 >> 7);
    track[9] = (unsigned char)(60 & 0x7F);
    make_frames(track + 70, TRACK_FRAMES, 0x33);
    memset(track + 70 + TRACK_FRAMES, 0, 128);
    memcpy(track + 70 + TRACK_FRAMES, "TAG", 3);
    write_rel(tracks, "song.mp3", track, track_len);

    CHECK(gtt_file_stream_open(obb_path, GTT_OPEN_READ, &obb_stream, &err) ==
          GTT_OK);
    CHECK(gtt_zip_open(obb_stream, 0, &zip, &err) == GTT_OK);
    entry = gtt_zip_find_station(zip, "mh", "osw");
    CHECK(entry != NULL);
    if (entry != NULL) {
        CHECK_EQ_U64(entry->method, GTT_ZIP_METHOD_STORE);
        CHECK(gtt_stream_window_open(obb_stream, entry->data_offset,
                                     entry->compressed_size, &window,
                                     &err) == GTT_OK);
        CHECK(gtt_osw_open_zip(window, &osw, &err) == GTT_OK);
        CHECK_EQ_U64(gtt_osw_count(osw), 3);
        CHECK(gtt_file_stream_open(out_path, GTT_OPEN_WRITE_TRUNCATE, &out,
                                   &err) == GTT_OK);
        CHECK(gtt_file_stream_open(out_idx_path, GTT_OPEN_WRITE_TRUNCATE,
                                   &out_idx, &err) == GTT_OK);
        gtt_osw_rebuild_options_init(&opts);
        /* Synthetic frames only exercise the container. */
        opts.match_slot_audio = 0;
        CHECK(gtt_osw_rebuild(osw, tracks, out, out_idx, &opts, &replaced,
                              &err) == GTT_OK);
        CHECK_EQ_U64(replaced, 2);
        gtt_stream_close(out_idx);
        gtt_stream_close(out);
        gtt_osw_close(osw);
    }

    /* Two slots, one track: the payload appears once. */
    CHECK_EQ_U64(test_file_size(out_path), TRACK_FRAMES + sizeof(jingle));

    gtt_zip_close(zip);
    gtt_stream_close(window);
    gtt_stream_close(obb_stream);
    free(track);
    free(inner);
    free(obb);
    test_rmrf(dir);
}

TEST_MAIN_BEGIN()
RUN(test_single_track_is_written_once);
RUN(test_estimate_errors);
RUN(test_rebuild_from_obb_window);
TEST_MAIN_END()
