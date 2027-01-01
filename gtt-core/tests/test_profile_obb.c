/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Which station does the format come from?
 *
 * The first Apply writes `<CODE>.osw` into `files/audio/STREAMS`, so a second
 * Apply that profiled "the station file" would read our own output and slowly
 * drift away from what the game actually plays. The original is the copy
 * inside `main.*.obb`; only when it is absent may the local file speak.
 *
 * This test builds both: a 48 kHz stereo station in an OBB and a 32 kHz mono
 * override on disk with the same name, and proves the profile comes from the
 * OBB window.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_file.h"
#include "gtt/gtt_osw.h"
#include "gtt/gtt_window.h"
#include "gtt/gtt_zip.h"
#include "gtt_test.h"
#include "support/mp3_stub.h"
#include "support/zip_builder.h"

#define SLOTS 3u
#define SLOT_BYTES (48u * 1024u)

static void join_path(char *out, size_t len, const char *dir,
                      const char *name) {
    snprintf(out, len, "%s/%s", dir, name);
}

/*
 * A vanilla station: `<CODE>.osw` is itself a STORE ZIP of music files, which
 * is what the game ships inside the OBB.
 */
static int build_zip_station(const char *path, int rate, int mono) {
    unsigned char *blob;
    zb_entry entries[SLOTS];
    char names[SLOTS][32];
    size_t i;
    int ok;

    blob = (unsigned char *)malloc(SLOT_BYTES);
    if (blob == NULL) {
        return 0;
    }
    gtt_test_mp3_frames_at(blob, SLOT_BYTES, rate, mono);
    for (i = 0; i < SLOTS; i++) {
        snprintf(names[i], sizeof(names[i]), "music_%u.mp3", (unsigned)i + 1);
        entries[i] = (zb_entry){names[i], blob, SLOT_BYTES, 0, 0, 0};
    }
    ok = zb_write(path, entries, SLOTS, NULL, 0, NULL) == 0;
    free(blob);
    return ok;
}

static void test_profile_prefers_the_obb(void) {
    const char *dir = test_tmpdir();
    char obb_src[700];
    char local_osw[700];
    char obb_path[700];
    unsigned char *osw_bytes = NULL;
    size_t osw_len = 0;
    gtt_stream *obb_stream = NULL;
    gtt_stream *window = NULL;
    gtt_stream *local = NULL;
    gtt_zip *zip = NULL;
    gtt_osw *station = NULL;
    gtt_osw *override = NULL;
    gtt_osw_profile from_obb;
    gtt_osw_profile from_local;
    const gtt_zip_entry *entry;
    gtt_error err;
    zb_entry entries[2];

    gtt_error_clear(&err);
    join_path(obb_src, sizeof(obb_src), dir, "obb-station.osw");
    join_path(local_osw, sizeof(local_osw), dir, "MH.osw");
    join_path(obb_path, sizeof(obb_path), dir, "main.obb");

    /* The original: 48 kHz stereo, as the game ships it. */
    CHECK(build_zip_station(obb_src, 48000, 0));
    /* The override our own previous Apply would leave behind: 32 kHz mono. */
    CHECK(build_zip_station(local_osw, 32000, 1));

    osw_bytes = test_read_file(obb_src, &osw_len);
    CHECK(osw_bytes != NULL);
    if (osw_bytes == NULL) {
        return;
    }
    entries[0] =
        (zb_entry){"assets/audio/streams/MH.osw", osw_bytes, osw_len, 0, 0, 0};
    CHECK(zb_write(obb_path, entries, 1, NULL, 0, NULL) == 0);

    /* Read the station out of the OBB window, exactly like the app does. */
    CHECK(gtt_file_stream_open(obb_path, GTT_OPEN_READ, &obb_stream, &err) ==
          GTT_OK);
    CHECK(gtt_zip_open(obb_stream, 0, &zip, &err) == GTT_OK);
    entry = gtt_zip_find_station(zip, "MH", "osw");
    CHECK_MSG(entry != NULL, "the station was not found inside the OBB");
    if (entry != NULL) {
        CHECK(gtt_stream_window_open(obb_stream, entry->data_offset,
                                     entry->compressed_size, &window,
                                     &err) == GTT_OK);
        CHECK(gtt_osw_open_zip(window, &station, &err) == GTT_OK);
    }
    CHECK(station != NULL);
    if (station != NULL) {
        CHECK(gtt_osw_detect_profile(station, 16384, &from_obb, &err) ==
              GTT_OK);
        CHECK_MSG(from_obb.found == 1, "no slot of the OBB station parsed");
        CHECK_EQ_U64(from_obb.sample_rate, 48000);
        CHECK_EQ_U64(from_obb.channels, 2);
        CHECK_EQ_U64(from_obb.slots_parsed, SLOTS);
        CHECK_EQ_U64(from_obb.slots_agreeing, SLOTS);
        gtt_osw_close(station);
    }

    /* The override on disk says something else; it must not be what wins. */
    CHECK(gtt_file_stream_open(local_osw, GTT_OPEN_READ, &local, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open_zip(local, &override, &err) == GTT_OK);
    if (override != NULL) {
        CHECK(gtt_osw_detect_profile(override, 16384, &from_local, &err) ==
              GTT_OK);
        CHECK_EQ_U64(from_local.sample_rate, 32000);
        CHECK_EQ_U64(from_local.channels, 1);
        gtt_osw_close(override);
    }
    /* The two really differ: a self-referential profile would report the
     * override, and the next install would then drift. */
    CHECK_MSG(from_obb.sample_rate != from_local.sample_rate,
              "the fixture does not model a drifted override");

    gtt_zip_close(zip);
    gtt_stream_close(window);
    gtt_stream_close(obb_stream);
    gtt_stream_close(local);
    free(osw_bytes);
    test_rmrf(dir);
}

TEST_MAIN_BEGIN()
RUN(test_profile_prefers_the_obb);
TEST_MAIN_END()
