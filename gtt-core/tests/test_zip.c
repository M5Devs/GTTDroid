/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_crc32.h"
#include "gtt/gtt_file.h"
#include "gtt/gtt_mem.h"
#include "gtt/gtt_zip.h"
#include "gtt_test.h"
#include "support/window_stream.h"
#include "support/zip_builder.h"

static void fill(unsigned char *buf, size_t n, unsigned seed) {
    size_t i;
    for (i = 0; i < n; i++) {
        buf[i] = (unsigned char)((i * 31u + seed * 17u + (i >> 3)) & 0xFF);
    }
}

static int extract_to_mem(gtt_zip *zip, const char *name, unsigned char **out,
                          size_t *out_len) {
    gtt_stream *mem = NULL;
    gtt_error err;
    const unsigned char *data;
    size_t size = 0;

    *out = NULL;
    *out_len = 0;
    gtt_error_clear(&err);
    if (gtt_mem_stream_new(&mem, &err) != GTT_OK) {
        return -1;
    }
    if (gtt_zip_extract(zip, name, mem, &err) != GTT_OK) {
        fprintf(stderr, "extract '%s' failed: %s\n", name, err.message);
        gtt_stream_close(mem);
        return -1;
    }
    data = gtt_mem_stream_data(mem, &size);
    *out = (unsigned char *)malloc(size ? size : 1);
    if (*out == NULL) {
        gtt_stream_close(mem);
        return -1;
    }
    if (size > 0) {
        memcpy(*out, data, size);
    }
    *out_len = size;
    gtt_stream_close(mem);
    return 0;
}

static int patch_file(const char *path, long offset, const void *data,
                      size_t len) {
    FILE *f = fopen(path, "r+b");
    if (f == NULL) {
        return -1;
    }
    if (fseek(f, offset, SEEK_SET) != 0) {
        fclose(f);
        return -1;
    }
    if (fwrite(data, 1, len, f) != len) {
        fclose(f);
        return -1;
    }
    return fclose(f) == 0 ? 0 : -1;
}

static long find_eocd(const char *path) {
    size_t size = 0;
    unsigned char *data = test_read_file(path, &size);
    long result = -1;
    size_t i;

    if (data == NULL) {
        return -1;
    }
    if (size >= 22) {
        for (i = size - 22 + 1; i-- > 0;) {
            if (data[i] == 0x50 && data[i + 1] == 0x4B && data[i + 2] == 0x05 &&
                data[i + 3] == 0x06) {
                result = (long)i;
                break;
            }
        }
    }
    free(data);
    return result;
}

static void build_standard_zip(const char *path, unsigned char **a,
                               unsigned char **b, unsigned char **c,
                               uint64_t *offsets) {
    zb_entry entries[3];

    *a = (unsigned char *)malloc(1000);
    *b = (unsigned char *)malloc(2000);
    *c = (unsigned char *)malloc(3000);
    fill(*a, 1000, 1);
    fill(*b, 2000, 2);
    fill(*c, 3000, 3);
    memset(entries, 0, sizeof(entries));
    entries[0].name = "alpha.bin";
    entries[0].data = *a;
    entries[0].size = 1000;
    entries[1].name = "dir/beta.bin";
    entries[1].data = *b;
    entries[1].size = 2000;
    entries[2].name = "gamma.bin";
    entries[2].data = *c;
    entries[2].size = 3000;
    CHECK(zb_write(path, entries, 3, NULL, 0, offsets) == 0);
}

static void test_list_and_extract(void) {
    const char *dir = test_tmpdir();
    char path[600];
    unsigned char *a;
    unsigned char *b;
    unsigned char *c;
    unsigned char *got = NULL;
    size_t got_len = 0;
    uint64_t offsets[3];
    gtt_stream *s = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;

    snprintf(path, sizeof(path), "%s/assets.obb", dir);
    build_standard_zip(path, &a, &b, &c, offsets);
    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_zip_count(zip), 3);
    CHECK_STREQ(gtt_zip_entry_at(zip, 0)->name, "alpha.bin");
    CHECK_STREQ(gtt_zip_entry_at(zip, 1)->name, "dir/beta.bin");
    CHECK_STREQ(gtt_zip_entry_at(zip, 2)->name, "gamma.bin");
    CHECK_EQ_U64(gtt_zip_entry_at(zip, 0)->compressed_size, 1000);
    CHECK_EQ_U64(gtt_zip_entry_at(zip, 0)->uncompressed_size, 1000);
    CHECK_EQ_U64(gtt_zip_entry_at(zip, 0)->crc32, gtt_crc32(0, a, 1000));
    CHECK_EQ_U64(gtt_zip_entry_at(zip, 0)->data_offset, offsets[0]);
    CHECK_EQ_U64(gtt_zip_entry_at(zip, 0)->method, GTT_ZIP_METHOD_STORE);
    CHECK(gtt_zip_entry_at(zip, 3) == NULL);
    CHECK(gtt_zip_find(zip, "dir/beta.bin") != NULL);
    CHECK(gtt_zip_find(zip, "missing") == NULL);
    CHECK(gtt_zip_is_dirty(zip) == 0);

    CHECK(extract_to_mem(zip, "alpha.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 1000);
    CHECK(memcmp(got, a, 1000) == 0);
    free(got);
    CHECK(extract_to_mem(zip, "dir/beta.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 2000);
    CHECK(memcmp(got, b, 2000) == 0);
    free(got);
    CHECK(extract_to_mem(zip, "gamma.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 3000);
    CHECK(memcmp(got, c, 3000) == 0);
    free(got);

    gtt_zip_close(zip);
    gtt_stream_close(s);
    free(a);
    free(b);
    free(c);
    test_rmrf(dir);
}

static void test_replace_smaller_keeps_size(void) {
    const char *dir = test_tmpdir();
    char path[600];
    unsigned char *a;
    unsigned char *b;
    unsigned char *c;
    unsigned char small[500];
    unsigned char same[1000];
    unsigned char *got = NULL;
    size_t got_len = 0;
    uint64_t offsets[3];
    int64_t before;
    gtt_stream *s = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;

    snprintf(path, sizeof(path), "%s/assets.obb", dir);
    build_standard_zip(path, &a, &b, &c, offsets);
    fill(small, sizeof(small), 9);
    before = test_file_size(path);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ_WRITE, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 1, &zip, &err) == GTT_OK);
    CHECK(gtt_zip_replace_bytes(zip, "dir/beta.bin", small, sizeof(small),
                                &err) == GTT_OK);
    CHECK(gtt_zip_is_dirty(zip) == 1);
    CHECK_EQ_U64(test_file_size(path), before);
    /* Exactly the same size takes the in-place path as well. */
    fill(same, sizeof(same), 33);
    CHECK(gtt_zip_replace_bytes(zip, "alpha.bin", same, sizeof(same), &err) ==
          GTT_OK);
    CHECK_EQ_U64(test_file_size(path), before);
    gtt_zip_close(zip);
    gtt_stream_close(s);

    /* Reopen from scratch: the archive must be structurally valid. */
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_zip_count(zip), 3);
    CHECK_EQ_U64(gtt_zip_find(zip, "dir/beta.bin")->compressed_size, 500);
    CHECK_EQ_U64(gtt_zip_find(zip, "dir/beta.bin")->crc32,
                 gtt_crc32(0, small, sizeof(small)));
    CHECK(extract_to_mem(zip, "dir/beta.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 500);
    CHECK(memcmp(got, small, 500) == 0);
    free(got);
    CHECK(extract_to_mem(zip, "alpha.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 1000);
    CHECK(memcmp(got, same, sizeof(same)) == 0);
    free(got);
    CHECK(extract_to_mem(zip, "gamma.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 3000);
    CHECK(memcmp(got, c, 3000) == 0);
    free(got);
    gtt_zip_close(zip);
    gtt_stream_close(s);
    free(a);
    free(b);
    free(c);
    test_rmrf(dir);
}

static void test_replace_larger_and_compact(void) {
    const char *dir = test_tmpdir();
    char path[600];
    char compact_path[600];
    unsigned char *a;
    unsigned char *b;
    unsigned char *c;
    unsigned char *big;
    unsigned char *got = NULL;
    size_t got_len = 0;
    uint64_t offsets[3];
    int64_t before;
    int64_t patched_size;
    int64_t compacted_size;
    zb_entry expected[3];
    uint64_t expected_size;
    gtt_stream *s = NULL;
    gtt_stream *out = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;

    snprintf(path, sizeof(path), "%s/assets.obb", dir);
    snprintf(compact_path, sizeof(compact_path), "%s/assets.compact.obb", dir);
    build_standard_zip(path, &a, &b, &c, offsets);
    big = (unsigned char *)malloc(8000);
    fill(big, 8000, 42);
    before = test_file_size(path);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ_WRITE, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 1, &zip, &err) == GTT_OK);
    CHECK(gtt_zip_replace_bytes(zip, "gamma.bin", big, 8000, &err) == GTT_OK);
    gtt_zip_close(zip);
    gtt_stream_close(s);

    patched_size = test_file_size(path);
    CHECK(patched_size > before);

    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_zip_count(zip), 3);
    CHECK_EQ_U64(gtt_zip_find(zip, "gamma.bin")->compressed_size, 8000);
    CHECK(extract_to_mem(zip, "gamma.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 8000);
    CHECK(memcmp(got, big, 8000) == 0);
    free(got);
    CHECK(extract_to_mem(zip, "alpha.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 1000);
    CHECK(memcmp(got, a, 1000) == 0);
    free(got);
    CHECK(extract_to_mem(zip, "dir/beta.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 2000);
    CHECK(memcmp(got, b, 2000) == 0);
    free(got);

    CHECK(gtt_file_stream_open(compact_path, GTT_OPEN_WRITE_TRUNCATE, &out,
                               &err) == GTT_OK);
    CHECK(gtt_zip_compact(zip, out, &err) == GTT_OK);
    gtt_stream_close(out);
    gtt_zip_close(zip);
    gtt_stream_close(s);

    compacted_size = test_file_size(compact_path);
    CHECK_MSG(compacted_size < patched_size,
              "compact (%lld) should be smaller than patched (%lld)",
              (long long)compacted_size, (long long)patched_size);
    memset(expected, 0, sizeof(expected));
    expected[0].name = "alpha.bin";
    expected[0].size = 1000;
    expected[1].name = "dir/beta.bin";
    expected[1].size = 2000;
    expected[2].name = "gamma.bin";
    expected[2].size = 8000;
    expected_size = zb_expected_compact_size(expected, 3);
    CHECK_EQ_U64(compacted_size, expected_size);

    CHECK(gtt_file_stream_open(compact_path, GTT_OPEN_READ, &s, &err) ==
          GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_OK);
    CHECK(extract_to_mem(zip, "gamma.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 8000);
    CHECK(memcmp(got, big, 8000) == 0);
    free(got);
    CHECK(extract_to_mem(zip, "dir/beta.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 2000);
    CHECK(memcmp(got, b, 2000) == 0);
    free(got);
    gtt_zip_close(zip);
    gtt_stream_close(s);
    free(a);
    free(b);
    free(c);
    free(big);
    test_rmrf(dir);
}

static void test_compact_reclaims_in_place_dead_space(void) {
    const char *dir = test_tmpdir();
    char path[600];
    char compact_path[600];
    unsigned char *a;
    unsigned char *b;
    unsigned char *c;
    unsigned char small[100];
    uint64_t offsets[3];
    zb_entry expected[3];
    int64_t before;
    int64_t after;
    gtt_stream *s = NULL;
    gtt_stream *out = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;

    snprintf(path, sizeof(path), "%s/assets.obb", dir);
    snprintf(compact_path, sizeof(compact_path), "%s/compact.obb", dir);
    build_standard_zip(path, &a, &b, &c, offsets);
    fill(small, sizeof(small), 5);
    before = test_file_size(path);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ_WRITE, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 1, &zip, &err) == GTT_OK);
    CHECK(gtt_zip_replace_bytes(zip, "gamma.bin", small, sizeof(small), &err) ==
          GTT_OK);
    CHECK_EQ_U64(test_file_size(path), before);
    gtt_zip_close(zip);
    gtt_stream_close(s);

    memset(expected, 0, sizeof(expected));
    expected[0].name = "alpha.bin";
    expected[0].size = 1000;
    expected[1].name = "dir/beta.bin";
    expected[1].size = 2000;
    expected[2].name = "gamma.bin";
    expected[2].size = sizeof(small);

    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_OK);
    CHECK(gtt_file_stream_open(compact_path, GTT_OPEN_WRITE_TRUNCATE, &out,
                               &err) == GTT_OK);
    CHECK(gtt_zip_compact(zip, out, &err) == GTT_OK);
    gtt_stream_close(out);
    gtt_zip_close(zip);
    gtt_stream_close(s);

    after = test_file_size(compact_path);
    CHECK_EQ_U64(after, zb_expected_compact_size(expected, 3));
    CHECK(after < before);
    free(a);
    free(b);
    free(c);
    test_rmrf(dir);
}

static void test_prepended_stub(void) {
    const char *dir = test_tmpdir();
    char path[600];
    unsigned char *a;
    unsigned char *b;
    unsigned char *c;
    unsigned char prefix[128];
    unsigned char *got = NULL;
    size_t got_len = 0;
    uint64_t offsets[3];
    zb_entry entries[3];
    gtt_stream *s = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;
    int64_t before;

    snprintf(path, sizeof(path), "%s/sfx.obb", dir);
    a = (unsigned char *)malloc(1000);
    b = (unsigned char *)malloc(2000);
    c = (unsigned char *)malloc(3000);
    fill(a, 1000, 1);
    fill(b, 2000, 2);
    fill(c, 3000, 3);
    memset(prefix, 0xAB, sizeof(prefix));
    memset(entries, 0, sizeof(entries));
    entries[0].name = "alpha.bin";
    entries[0].data = a;
    entries[0].size = 1000;
    entries[1].name = "dir/beta.bin";
    entries[1].data = b;
    entries[1].size = 2000;
    entries[2].name = "gamma.bin";
    entries[2].data = c;
    entries[2].size = 3000;
    CHECK(zb_write(path, entries, 3, prefix, sizeof(prefix), offsets) == 0);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_zip_count(zip), 3);
    CHECK_EQ_U64(gtt_zip_entry_at(zip, 0)->data_offset, offsets[0]);
    CHECK(extract_to_mem(zip, "gamma.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 3000);
    CHECK(memcmp(got, c, 3000) == 0);
    free(got);
    gtt_zip_close(zip);
    gtt_stream_close(s);

    before = test_file_size(path);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ_WRITE, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 1, &zip, &err) == GTT_OK);
    CHECK(gtt_zip_replace_bytes(zip, "alpha.bin", "tiny", 4, &err) == GTT_OK);
    CHECK_EQ_U64(test_file_size(path), before);
    gtt_zip_close(zip);
    gtt_stream_close(s);

    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_OK);
    CHECK(extract_to_mem(zip, "alpha.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 4);
    CHECK(memcmp(got, "tiny", 4) == 0);
    free(got);
    CHECK(extract_to_mem(zip, "dir/beta.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 2000);
    CHECK(memcmp(got, b, 2000) == 0);
    free(got);
    gtt_zip_close(zip);
    gtt_stream_close(s);
    free(a);
    free(b);
    free(c);
    test_rmrf(dir);
}

static void test_repeated_replacements(void) {
    const char *dir = test_tmpdir();
    char path[600];
    unsigned char *a;
    unsigned char *b;
    unsigned char *c;
    unsigned char *got = NULL;
    size_t got_len = 0;
    uint64_t offsets[3];
    unsigned char p1[10];
    unsigned char p2[6000];
    unsigned char p3[7000];
    gtt_stream *s = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;

    snprintf(path, sizeof(path), "%s/assets.obb", dir);
    build_standard_zip(path, &a, &b, &c, offsets);
    fill(p1, sizeof(p1), 11);
    fill(p2, sizeof(p2), 12);
    fill(p3, sizeof(p3), 13);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ_WRITE, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 1, &zip, &err) == GTT_OK);
    CHECK(gtt_zip_replace_bytes(zip, "alpha.bin", p1, sizeof(p1), &err) ==
          GTT_OK);
    CHECK(gtt_zip_replace_bytes(zip, "dir/beta.bin", p2, sizeof(p2), &err) ==
          GTT_OK);
    CHECK(gtt_zip_replace_bytes(zip, "alpha.bin", p3, sizeof(p3), &err) ==
          GTT_OK);
    CHECK(gtt_zip_replace_bytes(zip, "gamma.bin", "", 0, &err) == GTT_OK);
    gtt_zip_close(zip);
    gtt_stream_close(s);

    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_zip_count(zip), 3);
    CHECK(extract_to_mem(zip, "alpha.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 7000);
    CHECK(memcmp(got, p3, 7000) == 0);
    free(got);
    CHECK(extract_to_mem(zip, "dir/beta.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 6000);
    CHECK(memcmp(got, p2, 6000) == 0);
    free(got);
    CHECK(extract_to_mem(zip, "gamma.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 0);
    free(got);
    gtt_zip_close(zip);
    gtt_stream_close(s);
    free(a);
    free(b);
    free(c);
    test_rmrf(dir);
}

static void test_error_cases(void) {
    const char *dir = test_tmpdir();
    char path[600];
    zb_entry entries[3];
    unsigned char data_a[64];
    unsigned char data_b[64];
    unsigned char data_c[64];
    uint64_t offsets[3];
    gtt_stream *s = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;
    long eocd;
    unsigned char value[4];

    fill(data_a, sizeof(data_a), 1);
    fill(data_b, sizeof(data_b), 2);
    fill(data_c, sizeof(data_c), 3);
    memset(entries, 0, sizeof(entries));
    entries[0].name = "a.bin";
    entries[0].data = data_a;
    entries[0].size = sizeof(data_a);
    entries[1].name = "b.bin";
    entries[1].data = data_b;
    entries[1].size = sizeof(data_b);
    entries[1].method = 8;
    entries[2].name = "c.bin";
    entries[2].data = data_c;
    entries[2].size = sizeof(data_c);
    entries[2].flags = GTT_ZIP_FLAG_ENCRYPTED;
    snprintf(path, sizeof(path), "%s/errors.obb", dir);
    CHECK(zb_write(path, entries, 3, NULL, 0, offsets) == 0);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_zip_entry_at(zip, 1)->method, 8);
    {
        gtt_stream *sink = NULL;
        CHECK(gtt_mem_stream_new(&sink, &err) == GTT_OK);
        /* Method 8 is extracted by inflating now; this payload is not a real
         * DEFLATE stream, so the failure is a format/CRC one, not "we cannot
         * read compressed entries". */
        CHECK(gtt_zip_extract(zip, "b.bin", sink, &err) != GTT_OK);
        CHECK(gtt_zip_extract(zip, "c.bin", sink, &err) == GTT_ERR_ENCRYPTED);
        CHECK(gtt_zip_extract(zip, "missing", sink, &err) == GTT_ERR_NOT_FOUND);
        gtt_stream_close(sink);
    }
    CHECK(gtt_zip_replace_bytes(zip, "a.bin", "x", 1, &err) ==
          GTT_ERR_UNSUPPORTED); /* read-only handle */
    gtt_zip_close(zip);
    gtt_stream_close(s);

    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ_WRITE, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 1, &zip, &err) == GTT_OK);
    CHECK(gtt_zip_replace_bytes(zip, "b.bin", "x", 1, &err) ==
          GTT_ERR_COMPRESSED);
    CHECK(gtt_zip_replace_bytes(zip, "c.bin", "x", 1, &err) ==
          GTT_ERR_ENCRYPTED);
    CHECK(gtt_zip_replace_bytes(zip, "missing", "x", 1, &err) ==
          GTT_ERR_NOT_FOUND);
    CHECK(gtt_zip_replace(zip, "a.bin", NULL, 1, &err) ==
          GTT_ERR_INVALID_ARGUMENT);
    gtt_zip_close(zip);
    gtt_stream_close(s);

    /* CRC mismatch is detected on extract. */
    entries[0].bad_crc = 1;
    snprintf(path, sizeof(path), "%s/badcrc.obb", dir);
    CHECK(zb_write(path, entries, 1, NULL, 0, offsets) == 0);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_OK);
    {
        gtt_stream *sink = NULL;
        CHECK(gtt_mem_stream_new(&sink, &err) == GTT_OK);
        CHECK(gtt_zip_extract(zip, "a.bin", sink, &err) == GTT_ERR_CRC);
        gtt_stream_close(sink);
    }
    gtt_zip_close(zip);
    gtt_stream_close(s);

    /* ZIP64 marker in the EOCD. */
    snprintf(path, sizeof(path), "%s/zip64.obb", dir);
    CHECK(zb_write(path, entries, 1, NULL, 0, offsets) == 0);
    eocd = find_eocd(path);
    CHECK(eocd >= 0);
    memset(value, 0xFF, sizeof(value));
    CHECK(patch_file(path, eocd + 16, value, 4) == 0);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_ERR_ZIP64);
    gtt_stream_close(s);

    /* Multi-disk marker. */
    snprintf(path, sizeof(path), "%s/multidisk.obb", dir);
    CHECK(zb_write(path, entries, 1, NULL, 0, offsets) == 0);
    eocd = find_eocd(path);
    value[0] = 1;
    value[1] = 0;
    value[2] = 0;
    value[3] = 0;
    CHECK(patch_file(path, eocd + 4, value, 4) == 0);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_ERR_MULTI_DISK);
    gtt_stream_close(s);

    /* Truncated archive: no EOCD left. */
    {
        size_t size = 0;
        unsigned char *all;
        snprintf(path, sizeof(path), "%s/truncated.obb", dir);
        CHECK(zb_write(path, entries, 1, NULL, 0, offsets) == 0);
        all = test_read_file(path, &size);
        CHECK(all != NULL);
        CHECK(test_write_file(path, all, size - 6) == 0);
        free(all);
        CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
        CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_ERR_FORMAT);
        gtt_stream_close(s);
    }
    test_rmrf(dir);
}

static void test_data_descriptor_entries(void) {
    const char *dir = test_tmpdir();
    char path[600];
    zb_entry entries[2];
    unsigned char data_a[300];
    unsigned char data_b[200];
    uint64_t offsets[2];
    unsigned char small[50];
    unsigned char *got = NULL;
    size_t got_len = 0;
    gtt_stream *s = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;

    fill(data_a, sizeof(data_a), 21);
    fill(data_b, sizeof(data_b), 22);
    fill(small, sizeof(small), 23);
    memset(entries, 0, sizeof(entries));
    entries[0].name = "streamed.bin";
    entries[0].data = data_a;
    entries[0].size = sizeof(data_a);
    entries[0].flags = GTT_ZIP_FLAG_DATA_DESCRIPTOR;
    entries[1].name = "plain.bin";
    entries[1].data = data_b;
    entries[1].size = sizeof(data_b);
    snprintf(path, sizeof(path), "%s/dd.obb", dir);
    CHECK(zb_write(path, entries, 2, NULL, 0, offsets) == 0);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ_WRITE, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 1, &zip, &err) == GTT_OK);
    CHECK((gtt_zip_find(zip, "streamed.bin")->flags &
           GTT_ZIP_FLAG_DATA_DESCRIPTOR) != 0);
    CHECK(extract_to_mem(zip, "streamed.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, sizeof(data_a));
    CHECK(memcmp(got, data_a, sizeof(data_a)) == 0);
    free(got);
    CHECK(gtt_zip_replace_bytes(zip, "streamed.bin", small, sizeof(small),
                                &err) == GTT_OK);
    CHECK((gtt_zip_find(zip, "streamed.bin")->flags &
           GTT_ZIP_FLAG_DATA_DESCRIPTOR) == 0);
    gtt_zip_close(zip);
    gtt_stream_close(s);

    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 0, &zip, &err) == GTT_OK);
    CHECK((gtt_zip_find(zip, "streamed.bin")->flags &
           GTT_ZIP_FLAG_DATA_DESCRIPTOR) == 0);
    CHECK(extract_to_mem(zip, "streamed.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, sizeof(small));
    CHECK(memcmp(got, small, sizeof(small)) == 0);
    free(got);
    CHECK(extract_to_mem(zip, "plain.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, sizeof(data_b));
    CHECK(memcmp(got, data_b, sizeof(data_b)) == 0);
    free(got);
    gtt_zip_close(zip);
    gtt_stream_close(s);
    test_rmrf(dir);
}

static void test_custom_stream_window(void) {
    const char *dir = test_tmpdir();
    char path[600];
    unsigned char *a;
    unsigned char *b;
    unsigned char *c;
    unsigned char prefix[128];
    zb_entry entries[3];
    uint64_t offsets[3];
    unsigned char *got = NULL;
    size_t got_len = 0;
    int64_t file_size = 0;
    gtt_stream *file = NULL;
    gtt_stream *window = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;

    snprintf(path, sizeof(path), "%s/window.obb", dir);
    a = (unsigned char *)malloc(1000);
    b = (unsigned char *)malloc(2000);
    c = (unsigned char *)malloc(3000);
    fill(a, 1000, 1);
    fill(b, 2000, 2);
    fill(c, 3000, 3);
    memset(prefix, 0xCD, sizeof(prefix));
    memset(entries, 0, sizeof(entries));
    entries[0].name = "alpha.bin";
    entries[0].data = a;
    entries[0].size = 1000;
    entries[1].name = "dir/beta.bin";
    entries[1].data = b;
    entries[1].size = 2000;
    entries[2].name = "gamma.bin";
    entries[2].data = c;
    entries[2].size = 3000;
    CHECK(zb_write(path, entries, 3, prefix, sizeof(prefix), offsets) == 0);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ_WRITE, &file, &err) ==
          GTT_OK);
    CHECK(gtt_stream_size(file, &file_size) == GTT_OK);
    /* Expose only the ZIP itself, exactly like a window into a container. */
    CHECK(window_stream_new(file, (int64_t)sizeof(prefix),
                            file_size - (int64_t)sizeof(prefix), &window,
                            &err) == GTT_OK);
    CHECK(gtt_zip_open(window, 1, &zip, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_zip_count(zip), 3);
    CHECK_EQ_U64(gtt_zip_entry_at(zip, 0)->data_offset,
                 offsets[0] - sizeof(prefix));
    CHECK(extract_to_mem(zip, "gamma.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 3000);
    CHECK(memcmp(got, c, 3000) == 0);
    free(got);
    CHECK(gtt_zip_replace_bytes(zip, "alpha.bin", "tiny", 4, &err) == GTT_OK);
    CHECK(extract_to_mem(zip, "alpha.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 4);
    CHECK(memcmp(got, "tiny", 4) == 0);
    free(got);
    gtt_zip_close(zip);
    gtt_stream_close(window); /* also closes the file stream */

    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &file, &err) == GTT_OK);
    CHECK(gtt_stream_seek(file, (int64_t)sizeof(prefix), GTT_SEEK_SET) ==
          GTT_OK);
    CHECK(gtt_zip_open(file, 0, &zip, &err) == GTT_OK);
    CHECK(extract_to_mem(zip, "alpha.bin", &got, &got_len) == 0);
    CHECK_EQ_U64(got_len, 4);
    CHECK(memcmp(got, "tiny", 4) == 0);
    free(got);
    gtt_zip_close(zip);
    gtt_stream_close(file);
    free(a);
    free(b);
    free(c);
    test_rmrf(dir);
}

static void test_comment_preserved(void) {
    const char *dir = test_tmpdir();
    char path[600];
    unsigned char *a;
    unsigned char *b;
    unsigned char *c;
    uint64_t offsets[3];
    size_t size = 0;
    unsigned char *all;
    long eocd;
    unsigned char *grown;
    gtt_stream *s = NULL;
    gtt_zip *zip = NULL;
    gtt_error err;
    unsigned char big[4000];

    snprintf(path, sizeof(path), "%s/comment.obb", dir);
    build_standard_zip(path, &a, &b, &c, offsets);
    all = test_read_file(path, &size);
    CHECK(all != NULL);
    eocd = find_eocd(path);
    CHECK(eocd >= 0);
    grown = (unsigned char *)realloc(all, size + 5);
    CHECK(grown != NULL);
    memcpy(grown + size, "HELLO", 5);
    {
        unsigned char cl[2] = {5, 0};
        memcpy(grown + eocd + 20, cl, 2);
    }
    CHECK(test_write_file(path, grown, size + 5) == 0);
    free(grown);

    fill(big, sizeof(big), 77);
    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ_WRITE, &s, &err) == GTT_OK);
    CHECK(gtt_zip_open(s, 1, &zip, &err) == GTT_OK);
    CHECK(gtt_zip_replace_bytes(zip, "alpha.bin", big, sizeof(big), &err) ==
          GTT_OK);
    gtt_zip_close(zip);
    gtt_stream_close(s);

    all = test_read_file(path, &size);
    CHECK(all != NULL);
    CHECK(size >= 27);
    CHECK(memcmp(all + size - 5, "HELLO", 5) == 0);
    CHECK(all[size - 27] == 0x50 && all[size - 26] == 0x4B);
    free(all);
    free(a);
    free(b);
    free(c);
    test_rmrf(dir);
}

TEST_MAIN_BEGIN()
RUN(test_list_and_extract);
RUN(test_replace_smaller_keeps_size);
RUN(test_replace_larger_and_compact);
RUN(test_compact_reclaims_in_place_dead_space);
RUN(test_prepended_stub);
RUN(test_repeated_replacements);
RUN(test_error_cases);
RUN(test_data_descriptor_entries);
RUN(test_custom_stream_window);
RUN(test_comment_preserved);
TEST_MAIN_END()
