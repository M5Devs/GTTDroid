/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Archives larger than 2 GiB.
 *
 * GTA: SA 2.11.277 ships as a 2.46 GB AIO APK whose stations live at
 * assets/audio/streams/<CODE>.osw, past the 2 GiB mark. The archive here is
 * built sparse (one 2.3 GB hole grown with set_size) so the test needs about a
 * megabyte of disk, and the station sits behind the hole exactly like the real
 * one. Two layouts are covered: plain ZIP32 with 64-bit-clean offsets, and a
 * ZIP64 archive (end record + 0x0001 extras), which is what many packers emit
 * once an archive passes 2 GiB.
 *
 * Every offset that leaves the file layer is int64/uint64; these tests fail if
 * anything truncates to 32 bits or to a signed long.
 */

#include <stdio.h>
#include <string.h>

#if defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

#include "gtt/gtt_crc32.h"
#include "gtt/gtt_error.h"
#include "gtt/gtt_file.h"
#include "gtt/gtt_io.h"
#include "gtt/gtt_osw.h"
#include "gtt/gtt_window.h"
#include "gtt/gtt_zip.h"
#include "gtt_internal.h"
#include "gtt_test.h"

#define HOLE 2300000000ull /* > 2 Guint32 and > 2^31 signed */
#define STATION_NAME "assets/audio/streams/mh.osw"
#define IDX_NAME "assets/audio/streams/mh.osw.idx"

static const unsigned char k_payload_a[] = {
    0xFF, 0xFB, 0x90, 0x64, 1, 2, 3, 4, 5, 6, 7, 8};
static const unsigned char k_payload_b[] = {
    0xFF, 0xFB, 0x90, 0x64, 9, 10, 11, 12};

/*
 * Builds a small STORE-ZIP station: three entries, the first two shaped like
 * MPEG frames so gtt_osw_open_zip has something to read.
 */
static unsigned char *build_station(size_t *out_size) {
    static const struct {
        const char *name;
        const unsigned char *data;
        size_t size;
    } entries[3] = {
        {"sound_001", k_payload_a, sizeof(k_payload_a)},
        {"sound_002", k_payload_b, sizeof(k_payload_b)},
        {"track_01", k_payload_a, sizeof(k_payload_a)},
    };
    unsigned char *buf;
    size_t cap = 4096;
    size_t at = 0;
    uint64_t offsets[3];
    size_t i;

    buf = (unsigned char *)calloc(1, cap);
    if (buf == NULL) {
        return NULL;
    }
    for (i = 0; i < 3; i++) {
        size_t name_len = strlen(entries[i].name);
        unsigned char *h = buf + at;
        uint32_t crc = gtt_crc32(0, entries[i].data, entries[i].size);

        offsets[i] = at;
        gtt_put_le32(h, 0x04034b50u);
        gtt_put_le16(h + 4, 20);
        gtt_put_le16(h + 8, 0);
        gtt_put_le32(h + 14, crc);
        gtt_put_le32(h + 18, (uint32_t)entries[i].size);
        gtt_put_le32(h + 22, (uint32_t)entries[i].size);
        gtt_put_le16(h + 26, (uint16_t)name_len);
        memcpy(h + 30, entries[i].name, name_len);
        memcpy(h + 30 + name_len, entries[i].data, entries[i].size);
        at += 30 + name_len + entries[i].size;
    }
    {
        size_t cd_start = at;
        for (i = 0; i < 3; i++) {
            size_t name_len = strlen(entries[i].name);
            unsigned char *r = buf + at;
            uint32_t crc = gtt_crc32(0, entries[i].data, entries[i].size);

            gtt_put_le32(r, 0x02014b50u);
            gtt_put_le16(r + 4, 20);
            gtt_put_le16(r + 6, 20);
            gtt_put_le16(r + 10, 0);
            gtt_put_le32(r + 16, crc);
            gtt_put_le32(r + 20, (uint32_t)entries[i].size);
            gtt_put_le32(r + 24, (uint32_t)entries[i].size);
            gtt_put_le16(r + 28, (uint16_t)name_len);
            gtt_put_le32(r + 42, (uint32_t)offsets[i]);
            memcpy(r + 46, entries[i].name, name_len);
            at += 46 + name_len;
        }
        {
            unsigned char *e = buf + at;
            gtt_put_le32(e, 0x06054b50u);
            gtt_put_le16(e + 8, 3);
            gtt_put_le16(e + 10, 3);
            gtt_put_le32(e + 12, (uint32_t)(at - cd_start));
            gtt_put_le32(e + 16, (uint32_t)cd_start);
            at += 22;
        }
    }
    *out_size = at;
    return buf;
}

static void put_local(unsigned char *h, const char *name, uint64_t size,
                      uint32_t crc, int zip64) {
    uint16_t name_len = (uint16_t)strlen(name);

    memset(h, 0, 30);
    gtt_put_le32(h, 0x04034b50u);
    gtt_put_le16(h + 4, zip64 ? 45 : 20);
    gtt_put_le16(h + 8, 0);
    gtt_put_le32(h + 14, crc);
    if (zip64) {
        gtt_put_le32(h + 18, 0xFFFFFFFFu);
        gtt_put_le32(h + 22, 0xFFFFFFFFu);
        gtt_put_le16(h + 26, name_len);
        gtt_put_le16(h + 28, 20);
        memcpy(h + 30, name, name_len);
        gtt_put_le16(h + 30 + name_len, 0x0001u);
        gtt_put_le16(h + 32 + name_len, 16);
        {
            unsigned char *z = h + 34 + name_len;
            gtt_put_le32(z, (uint32_t)(size & 0xFFFFFFFFu));
            gtt_put_le32(z + 4, (uint32_t)(size >> 32));
            gtt_put_le32(z + 8, (uint32_t)(size & 0xFFFFFFFFu));
            gtt_put_le32(z + 12, (uint32_t)(size >> 32));
        }
    } else {
        gtt_put_le32(h + 18, (uint32_t)size);
        gtt_put_le32(h + 22, (uint32_t)size);
        gtt_put_le16(h + 26, name_len);
        memcpy(h + 30, name, name_len);
    }
}

static size_t local_size(const char *name, int zip64) {
    return 30 + strlen(name) + (zip64 ? 20 : 0);
}

/*
 * Writes the sparse archive: a dummy entry that claims HOLE bytes (whose data
 * is a hole), then the station and its .idx, then the Central Directory.
 */
static int build_archive(const char *path, int zip64) {
    gtt_error err;
    gtt_stream *s = NULL;
    unsigned char *station;
    size_t station_size = 0;
    unsigned char hdr[160];
    unsigned char idx[4] = {3, 0, 0, 0};
    struct {
        const char *name;
        uint32_t crc;
        uint64_t size;
        uint64_t offset;
    } entries[4];
    uint64_t pos = 0;
    size_t i;
    uint64_t cd_start;

    station = build_station(&station_size);
    if (station == NULL) {
        return -1;
    }
    gtt_error_clear(&err);
    if (gtt_file_stream_open(path, GTT_OPEN_WRITE_TRUNCATE, &s, &err) !=
        GTT_OK) {
        free(station);
        return -1;
    }

    /* Entry 0: the 2.3 GB hole. Header first, then grow past its payload. */
    put_local(hdr, "assets/models/gta3.img", HOLE, 0, zip64);
    if (gtt_stream_write_all(s, hdr, local_size("assets/models/gta3.img", zip64),
                             &err) != GTT_OK) {
        goto fail;
    }
    entries[0].name = "assets/models/gta3.img";
    entries[0].crc = 0;
    entries[0].size = HOLE;
    entries[0].offset = 0;
    pos = local_size("assets/models/gta3.img", zip64) + HOLE;
    if (gtt_stream_set_size(s, (int64_t)pos) != GTT_OK ||
        gtt_stream_seek(s, (int64_t)pos, GTT_SEEK_SET) != GTT_OK) {
        goto fail;
    }

    entries[1].name = STATION_NAME;
    entries[1].crc = gtt_crc32(0, station, station_size);
    entries[1].size = station_size;
    entries[1].offset = pos;
    put_local(hdr, STATION_NAME, station_size, entries[1].crc, zip64);
    if (gtt_stream_write_all(s, hdr, local_size(STATION_NAME, zip64), &err) !=
            GTT_OK ||
        gtt_stream_write_all(s, station, station_size, &err) != GTT_OK) {
        goto fail;
    }
    pos += local_size(STATION_NAME, zip64) + station_size;

    entries[2].name = IDX_NAME;
    entries[2].crc = gtt_crc32(0, idx, sizeof(idx));
    entries[2].size = sizeof(idx);
    entries[2].offset = pos;
    put_local(hdr, IDX_NAME, sizeof(idx), entries[2].crc, zip64);
    if (gtt_stream_write_all(s, hdr, local_size(IDX_NAME, zip64), &err) !=
            GTT_OK ||
        gtt_stream_write_all(s, idx, sizeof(idx), &err) != GTT_OK) {
        goto fail;
    }
    pos += local_size(IDX_NAME, zip64) + sizeof(idx);

    /* One more station so a wrong match would be noticed. */
    entries[3].name = "assets/audio/streams/ch.osw";
    entries[3].crc = gtt_crc32(0, station, station_size);
    entries[3].size = station_size;
    entries[3].offset = pos;
    put_local(hdr, entries[3].name, station_size, entries[3].crc, zip64);
    if (gtt_stream_write_all(s, hdr, local_size(entries[3].name, zip64),
                             &err) != GTT_OK ||
        gtt_stream_write_all(s, station, station_size, &err) != GTT_OK) {
        goto fail;
    }
    pos += local_size(entries[3].name, zip64) + station_size;

    cd_start = pos;
    for (i = 0; i < 4; i++) {
        unsigned char rec[160];
        size_t name_len = strlen(entries[i].name);
        size_t extra = 0;

        memset(rec, 0, sizeof(rec));
        gtt_put_le32(rec, 0x02014b50u);
        gtt_put_le16(rec + 4, zip64 ? 45 : 20);
        gtt_put_le16(rec + 6, zip64 ? 45 : 20);
        gtt_put_le16(rec + 10, 0);
        gtt_put_le32(rec + 16, entries[i].crc);
        if (zip64) {
            gtt_put_le32(rec + 20, 0xFFFFFFFFu);
            gtt_put_le32(rec + 24, 0xFFFFFFFFu);
            gtt_put_le32(rec + 42, 0xFFFFFFFFu);
            extra = 28; /* 4-byte header + three 64-bit values */
        } else {
            gtt_put_le32(rec + 20, (uint32_t)entries[i].size);
            gtt_put_le32(rec + 24, (uint32_t)entries[i].size);
            gtt_put_le32(rec + 42, (uint32_t)entries[i].offset);
        }
        gtt_put_le16(rec + 28, (uint16_t)name_len);
        gtt_put_le16(rec + 30, (uint16_t)extra);
        memcpy(rec + 46, entries[i].name, name_len);
        if (zip64) {
            unsigned char *z = rec + 46 + name_len;
            gtt_put_le16(z, 0x0001u);
            gtt_put_le16(z + 2, 24);
            gtt_put_le32(z + 4, (uint32_t)(entries[i].size & 0xFFFFFFFFu));
            gtt_put_le32(z + 8, (uint32_t)(entries[i].size >> 32));
            gtt_put_le32(z + 12, (uint32_t)(entries[i].size & 0xFFFFFFFFu));
            gtt_put_le32(z + 16, (uint32_t)(entries[i].size >> 32));
            gtt_put_le32(z + 20, (uint32_t)(entries[i].offset & 0xFFFFFFFFu));
            gtt_put_le32(z + 24, (uint32_t)(entries[i].offset >> 32));
        }
        if (gtt_stream_write_all(s, rec, 46 + name_len + extra, &err) !=
            GTT_OK) {
            goto fail;
        }
        pos += 46 + name_len + extra;
    }
    {
        unsigned char tail[98];
        memset(tail, 0, sizeof(tail));
        if (zip64) {
            gtt_put_le32(tail, 0x06064b50u);
            gtt_put_le32(tail + 4, 44);
            gtt_put_le16(tail + 12, 45);
            gtt_put_le16(tail + 14, 45);
            gtt_put_le64(tail + 24, 4);
            gtt_put_le64(tail + 32, 4);
            gtt_put_le64(tail + 40, pos - cd_start);
            gtt_put_le64(tail + 48, cd_start);
            gtt_put_le32(tail + 56, 0x07064b50u);
            gtt_put_le64(tail + 64, pos);
            gtt_put_le32(tail + 72, 1);
            gtt_put_le32(tail + 76, 0x06054b50u);
            gtt_put_le16(tail + 84, 0xFFFFu);
            gtt_put_le16(tail + 86, 0xFFFFu);
            gtt_put_le32(tail + 88, 0xFFFFFFFFu);
            gtt_put_le32(tail + 92, 0xFFFFFFFFu);
            if (gtt_stream_write_all(s, tail, 98, &err) != GTT_OK) {
                goto fail;
            }
        } else {
            gtt_put_le32(tail, 0x06054b50u);
            gtt_put_le16(tail + 8, 4);
            gtt_put_le16(tail + 10, 4);
            gtt_put_le32(tail + 12, (uint32_t)(pos - cd_start));
            gtt_put_le32(tail + 16, (uint32_t)cd_start);
            if (gtt_stream_write_all(s, tail, 22, &err) != GTT_OK) {
                goto fail;
            }
        }
    }
    gtt_stream_close(s);
    free(station);
    return 0;

fail:
    fprintf(stderr, "  build_archive failed: %s\n", err.message);
    gtt_stream_close(s);
    free(station);
    return -1;
}

#if defined(__linux__) || defined(__APPLE__)
static long rss_kib(void) {
    struct rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) != 0) {
        return 0;
    }
#if defined(__APPLE__)
    return ru.ru_maxrss / 1024;
#else
    return (long)ru.ru_maxrss;
#endif
}
#else
static long rss_kib(void) { return 0; }
#endif

static void check_archive(const char *path, int zip64) {
    gtt_error err;
    gtt_stream *stream = NULL;
    gtt_stream *window = NULL;
    gtt_zip *zip = NULL;
    gtt_osw *osw = NULL;
    const gtt_zip_entry *entry;
    const gtt_zip_entry *idx;
    uint64_t offset = 0;
    long before = rss_kib();
    long after;

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &stream, &err) == GTT_OK);
    CHECK(gtt_zip_open(stream, 0, &zip, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_zip_count(zip), 4);

    entry = gtt_zip_find_station(zip, "MH", "osw");
    CHECK_MSG(entry != NULL, "find_station(MH) returned nothing: %s",
              err.message);
    if (entry == NULL) {
        gtt_zip_close(zip);
        gtt_stream_close(stream);
        return;
    }
    CHECK_STREQ(entry->name, STATION_NAME);
    offset = entry->data_offset;
    CHECK_MSG(offset > HOLE, "station offset %llu is not past the hole",
              (unsigned long long)offset);
    idx = gtt_zip_find_station(zip, "mh", "osw.idx");
    CHECK_MSG(idx != NULL, "the companion .idx was not found");
    if (idx != NULL) {
        CHECK_STREQ(idx->name, IDX_NAME);
    }

    CHECK(gtt_stream_window_open(stream, entry->data_offset,
                                 entry->compressed_size, &window, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open_zip(window, &osw, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_osw_count(osw), 3);
    if (gtt_osw_count(osw) == 3) {
        const gtt_osw_entry *e0 = gtt_osw_entry_at(osw, 0);
        unsigned char head[sizeof(k_payload_a)];
        size_t got = 0;
        CHECK(e0 != NULL);
        if (e0 != NULL) {
            CHECK(gtt_osw_read_entry(osw, e0, 0, head, sizeof(head), &got,
                                     &err) == GTT_OK);
            CHECK_EQ_U64(got, sizeof(k_payload_a));
            CHECK(memcmp(head, k_payload_a, sizeof(k_payload_a)) == 0);
        }
    }
    gtt_osw_close(osw);
    gtt_stream_close(window);

    CHECK_EQ_U64(gtt_zip_is_zip64(zip), zip64 ? 1 : 0);
    if (zip64) {
        /* In-place patching is ZIP32-only on purpose: the offsets it would
         * have to rewrite live in 64-bit fields. */
        CHECK(gtt_zip_replace_bytes(zip, STATION_NAME, "x", 1, &err) ==
              GTT_ERR_UNSUPPORTED); /* read-only handle refuses first */
    }
    gtt_zip_close(zip);
    gtt_stream_close(stream);

    if (zip64) {
        gtt_stream *rw = NULL;
        gtt_zip *rw_zip = NULL;
        gtt_error_clear(&err);
        CHECK(gtt_file_stream_open(path, GTT_OPEN_READ_WRITE, &rw, &err) ==
              GTT_OK);
        CHECK(gtt_zip_open(rw, 1, &rw_zip, &err) == GTT_OK);
        CHECK_MSG(gtt_zip_replace_bytes(rw_zip, STATION_NAME, "x", 1, &err) ==
                      GTT_ERR_ZIP64,
                  "a ZIP64 archive accepted an in-place replace");
        gtt_zip_close(rw_zip);
        gtt_stream_close(rw);
    }

    after = rss_kib();
    CHECK_MSG(after - before < 16 * 1024,
              "RSS grew by %ld KiB while opening a sparse archive", after - before);
    printf("  %s: offset %llu, RSS delta %ld KiB\n",
           zip64 ? "ZIP64" : "ZIP32", (unsigned long long)offset,
           after - before);
}

static void test_sparse_zip32(void) {
    const char *dir = test_tmpdir();
    char path[512];
    snprintf(path, sizeof(path), "%s/sparse32.apk", dir);
    CHECK(build_archive(path, 0) == 0);
    check_archive(path, 0);
}

static void test_sparse_zip64(void) {
    const char *dir = test_tmpdir();
    char path[512];
    snprintf(path, sizeof(path), "%s/sparse64.apk", dir);
    CHECK(build_archive(path, 1) == 0);
    check_archive(path, 1);
}

static void test_sparse_compact_refused(void) {
    const char *dir = test_tmpdir();
    char path[512];
    char out[512];
    gtt_error err;
    gtt_stream *stream = NULL;
    gtt_stream *dst = NULL;
    gtt_zip *zip = NULL;

    snprintf(path, sizeof(path), "%s/sparse64b.apk", dir);
    snprintf(out, sizeof(out), "%s/compact.obb", dir);
    CHECK(build_archive(path, 1) == 0);
    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &stream, &err) == GTT_OK);
    CHECK(gtt_zip_open(stream, 0, &zip, &err) == GTT_OK);
    CHECK(gtt_file_stream_open(out, GTT_OPEN_WRITE_TRUNCATE, &dst, &err) ==
          GTT_OK);
    CHECK(gtt_zip_compact(zip, dst, &err) == GTT_ERR_ZIP64);
    gtt_stream_close(dst);
    gtt_zip_close(zip);
    gtt_stream_close(stream);
}

TEST_MAIN_BEGIN()
RUN(test_sparse_zip32);
RUN(test_sparse_zip64);
RUN(test_sparse_compact_refused);
TEST_MAIN_END()
