/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Station lookup inside an OBB: different stores ship different spellings
 * ("audio/STREAMS", "Audio/Streams", "streams/", wrapper directories, even
 * backslashes), and a modded OBB can put the .osw anywhere. The lookup must
 * never depend on one exact string, and must be able to show what it did find.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_file.h"
#include "gtt/gtt_zip.h"
#include "gtt_test.h"
#include "support/zip_builder.h"

static const unsigned char k_osw[] = {0x50, 0x4B, 0x03, 0x04, 1, 2, 3, 4};
static const unsigned char k_idx[] = {8, 0, 0, 0, 1, 2};
static const unsigned char k_tex[] = {'T', 'E', 'X'};

static gtt_zip *open_zip(const char *path, gtt_stream **stream_out,
                         gtt_error *err) {
    gtt_stream *stream = NULL;
    gtt_zip *zip = NULL;

    if (gtt_file_stream_open(path, GTT_OPEN_READ, &stream, err) != GTT_OK) {
        return NULL;
    }
    if (gtt_zip_open(stream, 0, &zip, err) != GTT_OK) {
        gtt_stream_close(stream);
        return NULL;
    }
    *stream_out = stream;
    return zip;
}

/* Retail-like OBB: wrapper directory, mixed case, decoy prefixes. */
static void test_mixed_case_lookup(void) {
    const char *dir = test_tmpdir();
    char path[600];
    gtt_stream *stream = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;
    const gtt_zip_entry *entry;
    zb_entry entries[] = {
        {"TEXDB/TEXDB.dat", k_tex, sizeof(k_tex), 0, 0, 0},
        {"Audio/Streams/MH.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"Audio/Streams/MH.osw.idx", k_idx, sizeof(k_idx), 0, 0, 0},
        {"Audio/Streams/MHZ.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"audio\\STREAMS\\CS.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"docs/readme.txt", k_tex, sizeof(k_tex), 0, 0, 0},
    };

    gtt_error_clear(&err);
    snprintf(path, sizeof(path), "%s/main.obb", dir);
    CHECK(zb_write(path, entries, 6, NULL, 0, NULL) == 0);
    zip = open_zip(path, &stream, &err);
    CHECK(zip != NULL);
    if (zip == NULL) {
        test_rmrf(dir);
        return;
    }

    /* Case-insensitive on both the directory and the code. */
    entry = gtt_zip_find_station(zip, "MH", "osw");
    CHECK(entry != NULL);
    CHECK_STREQ(entry ? entry->name : "", "Audio/Streams/MH.osw");
    entry = gtt_zip_find_station(zip, "mh", NULL);
    CHECK(entry != NULL);
    CHECK_STREQ(entry ? entry->name : "", "Audio/Streams/MH.osw");
    entry = gtt_zip_find_station(zip, "Mh", "OSW");
    CHECK(entry != NULL);
    CHECK_STREQ(entry ? entry->name : "", "Audio/Streams/MH.osw");

    /* The companion index uses the same rules. */
    entry = gtt_zip_find_station(zip, "mh", "osw.idx");
    CHECK(entry != NULL);
    CHECK_STREQ(entry ? entry->name : "", "Audio/Streams/MH.osw.idx");

    /* Backslashes are separators too. */
    entry = gtt_zip_find_station(zip, "cs", "osw");
    CHECK(entry != NULL);
    CHECK_STREQ(entry ? entry->name : "", "audio\\STREAMS\\CS.osw");

    /* "MHZ" must not satisfy a lookup for "MH". */
    entry = gtt_zip_find_station(zip, "MHZ", "osw");
    CHECK(entry != NULL);
    entry = gtt_zip_find_station(zip, "BE", "osw");
    CHECK(entry == NULL);
    entry = gtt_zip_find_station(zip, "", "osw");
    CHECK(entry == NULL);
    entry = gtt_zip_find_station(NULL, "MH", "osw");
    CHECK(entry == NULL);

    gtt_zip_close(zip);
    gtt_stream_close(stream);
    test_rmrf(dir);
}

static void test_fallback_layouts(void) {
    const char *dir = test_tmpdir();
    char path[600];
    gtt_stream *stream = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;
    const gtt_zip_entry *entry;

    /* Tier 2: no "audio/" level. */
    zb_entry flat[] = {
        {"streams/mh.osw", k_osw, sizeof(k_osw), 0, 0, 0},
    };
    gtt_error_clear(&err);
    snprintf(path, sizeof(path), "%s/flat.obb", dir);
    CHECK(zb_write(path, flat, 1, NULL, 0, NULL) == 0);
    zip = open_zip(path, &stream, &err);
    CHECK(zip != NULL);
    entry = gtt_zip_find_station(zip, "MH", "osw");
    CHECK(entry != NULL);
    CHECK_STREQ(entry ? entry->name : "", "streams/mh.osw");
    gtt_zip_close(zip);
    gtt_stream_close(stream);

    /* Tier 3: a repacked OBB with the .osw at the root. */
    {
        zb_entry root[] = {
            {"mh.osw", k_osw, sizeof(k_osw), 0, 0, 0},
            {"mh.osw.idx", k_idx, sizeof(k_idx), 0, 0, 0},
        };
        snprintf(path, sizeof(path), "%s/root.obb", dir);
        CHECK(zb_write(path, root, 2, NULL, 0, NULL) == 0);
        zip = open_zip(path, &stream, &err);
        CHECK(zip != NULL);
        entry = gtt_zip_find_station(zip, "MH", "osw");
        CHECK(entry != NULL);
        CHECK_STREQ(entry ? entry->name : "", "mh.osw");
        gtt_zip_close(zip);
        gtt_stream_close(stream);
    }

    /* Tier 1 wins over tier 3 when both exist. */
    {
        zb_entry both[] = {
            {"mh.osw", k_osw, sizeof(k_osw), 0, 0, 0},
            {"assets/AUDIO/streams/MH.OSW", k_osw, sizeof(k_osw), 0, 0, 0},
        };
        snprintf(path, sizeof(path), "%s/both.obb", dir);
        CHECK(zb_write(path, both, 2, NULL, 0, NULL) == 0);
        zip = open_zip(path, &stream, &err);
        CHECK(zip != NULL);
        entry = gtt_zip_find_station(zip, "mh", "osw");
        CHECK(entry != NULL);
        CHECK_STREQ(entry ? entry->name : "", "assets/AUDIO/streams/MH.OSW");
        gtt_zip_close(zip);
        gtt_stream_close(stream);
    }

    test_rmrf(dir);
}

static void test_samples_for_diagnostics(void) {
    const char *dir = test_tmpdir();
    char path[600];
    gtt_stream *stream = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;
    const char *samples[10];
    size_t count;
    size_t i;
    zb_entry entries[] = {
        {"TEXDB/TEXDB.dat", k_tex, sizeof(k_tex), 0, 0, 0},
        {"audio/streams/AA.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"audio/streams/AB.OSW", k_osw, sizeof(k_osw), 0, 0, 0},
        {"audio/streams/AC.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"audio/streams/AD.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"audio/streams/AE.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"audio/streams/AF.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"audio/streams/AG.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"audio/streams/AH.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"audio/streams/AI.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"audio/streams/AJ.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"audio/streams/AK.osw", k_osw, sizeof(k_osw), 0, 0, 0},
        {"audio/streams/notes.txt", k_tex, sizeof(k_tex), 0, 0, 0},
    };

    gtt_error_clear(&err);
    snprintf(path, sizeof(path), "%s/samples.obb", dir);
    CHECK(zb_write(path, entries, 13, NULL, 0, NULL) == 0);
    zip = open_zip(path, &stream, &err);
    CHECK(zip != NULL);
    if (zip == NULL) {
        test_rmrf(dir);
        return;
    }

    /* The caller asks for at most 10; every sample is a .osw. */
    count = gtt_zip_collect_stream_samples(zip, samples, 10);
    CHECK_EQ_U64(count, 10);
    for (i = 0; i < count; i++) {
        size_t len = strlen(samples[i]);
        CHECK(len > 4);
        CHECK(strcmp(samples[i] + len - 4, ".osw") == 0 ||
              strcmp(samples[i] + len - 4, ".OSW") == 0);
    }
    /* A smaller cap is honoured. */
    CHECK_EQ_U64(gtt_zip_collect_stream_samples(zip, samples, 3), 3);
    CHECK_EQ_U64(gtt_zip_collect_stream_samples(zip, samples, 0), 0);
    CHECK_EQ_U64(gtt_zip_collect_stream_samples(NULL, samples, 10), 0);

    gtt_zip_close(zip);
    gtt_stream_close(stream);
    test_rmrf(dir);
}

TEST_MAIN_BEGIN()
RUN(test_mixed_case_lookup);
RUN(test_fallback_layouts);
RUN(test_samples_for_diagnostics);
TEST_MAIN_END()
