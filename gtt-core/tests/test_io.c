/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#include "gtt/gtt_crc32.h"
#include "gtt/gtt_error.h"
#include "gtt/gtt_file.h"
#include "gtt/gtt_io.h"
#include "gtt/gtt_mem.h"
#include "gtt_dir.h"
#include "gtt_internal.h"
#include "gtt_test.h"

static void test_mem_stream_roundtrip(void) {
    gtt_stream *s = NULL;
    gtt_error err;
    unsigned char buf[16];
    size_t got = 0;
    int64_t ssize = 0;
    size_t size = 0;
    const unsigned char *data;
    int64_t pos = 0;

    gtt_error_clear(&err);
    CHECK(gtt_mem_stream_new(&s, &err) == GTT_OK);
    CHECK(gtt_stream_write_all(s, "hello", 5, &err) == GTT_OK);
    CHECK(gtt_stream_tell(s, &pos) == GTT_OK);
    CHECK_EQ_U64(pos, 5);
    CHECK(gtt_stream_size(s, &ssize) == GTT_OK);
    CHECK_EQ_U64(ssize, 5);
    CHECK(gtt_stream_seek(s, 0, GTT_SEEK_SET) == GTT_OK);
    CHECK(gtt_stream_read_exact(s, buf, 5, &err) == GTT_OK);
    CHECK(memcmp(buf, "hello", 5) == 0);
    CHECK(gtt_stream_read(s, buf, sizeof(buf), &got) == GTT_OK);
    CHECK_EQ_U64(got, 0);
    data = gtt_mem_stream_data(s, &size);
    CHECK(data != NULL);
    CHECK_EQ_U64(size, 5);
    CHECK(memcmp(data, "hello", 5) == 0);

    CHECK(gtt_stream_seek(s, 2, GTT_SEEK_SET) == GTT_OK);
    CHECK(gtt_stream_set_size(s, 2) == GTT_OK);
    CHECK(gtt_stream_size(s, &ssize) == GTT_OK);
    CHECK_EQ_U64(ssize, 2);
    CHECK(gtt_stream_seek(s, 0, GTT_SEEK_END) == GTT_OK);
    CHECK(gtt_stream_tell(s, &pos) == GTT_OK);
    CHECK_EQ_U64(pos, 2);
    gtt_stream_close(s);
}

static void test_mem_stream_read_only(void) {
    gtt_stream *s = NULL;
    gtt_error err;
    unsigned char buf[4];
    size_t got = 0;

    gtt_error_clear(&err);
    CHECK(gtt_mem_stream_from("abcd", 4, &s, &err) == GTT_OK);
    CHECK(gtt_stream_read(s, buf, 4, &got) == GTT_OK);
    CHECK_EQ_U64(got, 4);
    CHECK(memcmp(buf, "abcd", 4) == 0);
    CHECK(gtt_stream_write(s, "x", 1, &got) == GTT_ERR_UNSUPPORTED);
    CHECK(gtt_stream_set_size(s, 0) == GTT_ERR_UNSUPPORTED);
    gtt_stream_close(s);
}

static void test_file_stream(void) {
    const char *dir = test_tmpdir();
    char path[600];
    gtt_stream *s = NULL;
    gtt_error err;
    unsigned char buf[8];
    int64_t size = 0;
    size_t got = 0;

    snprintf(path, sizeof(path), "%s/data.bin", dir);
    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_WRITE_TRUNCATE, &s, &err) ==
          GTT_OK);
    CHECK(gtt_stream_write_all(s, "0123456789", 10, &err) == GTT_OK);
    CHECK(gtt_stream_size(s, &size) == GTT_OK);
    CHECK_EQ_U64(size, 10);
    CHECK(gtt_stream_seek(s, 4, GTT_SEEK_SET) == GTT_OK);
    CHECK(gtt_stream_read_exact(s, buf, 3, &err) == GTT_OK);
    CHECK(memcmp(buf, "456", 3) == 0);
    CHECK(gtt_stream_set_size(s, 6) == GTT_OK);
    CHECK(gtt_stream_size(s, &size) == GTT_OK);
    CHECK_EQ_U64(size, 6);
    gtt_stream_close(s);

    CHECK(gtt_file_exists(path) == 1);
    CHECK_EQ_U64(gtt_file_size(path, &size, &err), GTT_OK);
    CHECK_EQ_U64(size, 6);

    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &s, &err) == GTT_OK);
    CHECK(gtt_stream_seek(s, -2, GTT_SEEK_END) == GTT_OK);
    CHECK(gtt_stream_read(s, buf, 8, &got) == GTT_OK);
    CHECK_EQ_U64(got, 2);
    CHECK(memcmp(buf, "45", 2) == 0);
    gtt_stream_close(s);

    CHECK(gtt_file_stream_open("/nonexistent/gtt/x", GTT_OPEN_READ, &s, &err) ==
          GTT_ERR_NOT_FOUND);
    CHECK(gtt_remove_file(path, &err) == GTT_OK);
    CHECK(gtt_file_exists(path) == 0);
    test_rmrf(dir);
}

static void test_stream_copy_crc(void) {
    gtt_stream *src = NULL;
    gtt_stream *dst = NULL;
    gtt_error err;
    unsigned char buf[7];
    uint32_t crc = 0;
    size_t size = 0;
    const unsigned char *data;

    gtt_error_clear(&err);
    CHECK(gtt_mem_stream_new(&src, &err) == GTT_OK);
    CHECK(gtt_mem_stream_new(&dst, &err) == GTT_OK);
    CHECK(gtt_stream_write_all(src, "abcdefghij", 10, &err) == GTT_OK);
    CHECK(gtt_stream_seek(src, 0, GTT_SEEK_SET) == GTT_OK);
    CHECK(gtt_stream_copy(src, dst, 10, buf, sizeof(buf), &crc, &err) ==
          GTT_OK);
    CHECK_EQ_U64(crc, gtt_crc32(0, "abcdefghij", 10));
    data = gtt_mem_stream_data(dst, &size);
    CHECK_EQ_U64(size, 10);
    CHECK(memcmp(data, "abcdefghij", 10) == 0);

    /* A short source must be reported, not silently truncated. */
    CHECK(gtt_stream_seek(src, 0, GTT_SEEK_SET) == GTT_OK);
    CHECK(gtt_stream_copy(src, dst, 11, buf, sizeof(buf), NULL, &err) ==
          GTT_ERR_TRUNCATED);
    gtt_stream_close(src);
    gtt_stream_close(dst);
}

static void test_name_policy(void) {
    CHECK(gtt_name_is_safe("sound_001.mp3", 13) == 1);
    CHECK(gtt_name_is_safe("a/b/c.wav", 9) == 1);
    CHECK(gtt_name_is_safe("", 0) == 0);
    CHECK(gtt_name_is_safe("/etc/passwd", 11) == 0);
    CHECK(gtt_name_is_safe("../x", 4) == 0);
    CHECK(gtt_name_is_safe("a/../b", 6) == 0);
    CHECK(gtt_name_is_safe("a//b", 4) == 0);
    CHECK(gtt_name_is_safe("C:evil", 6) == 0);
    CHECK(gtt_name_is_safe("a\\b", 3) == 0);
    CHECK(gtt_name_is_safe("..", 2) == 0);
    CHECK(gtt_name_is_safe("a/..", 4) == 0);
    CHECK(gtt_name_is_safe("a/.", 3) == 0);
    CHECK(gtt_name_is_safe("a/", 2) == 0);
    CHECK(gtt_name_is_safe("ok.txt", 6) == 1);
}

static void test_status_strings(void) {
    CHECK_STREQ(gtt_status_name(GTT_OK), "GTT_OK");
    CHECK_STREQ(gtt_status_name(GTT_ERR_CRC), "GTT_ERR_CRC");
    CHECK_STREQ(gtt_status_name((gtt_status)9999), "GTT_ERR_UNKNOWN");
    CHECK(strlen(gtt_status_message(GTT_ERR_ZIP64)) > 0);
    CHECK_STREQ(gtt_version_string(), "0.1.0");
}

static void test_error_set(void) {
    gtt_error err;
    gtt_error_clear(&err);
    CHECK_EQ_U64(err.code, GTT_OK);
    CHECK_EQ_U64(err.offset, (uint64_t)-1);
    CHECK_EQ_U64(gtt_error_set(&err, GTT_ERR_RANGE, 42, "bad %d", 7),
                 GTT_ERR_RANGE);
    CHECK_EQ_U64(err.code, GTT_ERR_RANGE);
    CHECK_EQ_U64(err.offset, 42);
    CHECK_STREQ(err.message, "bad 7");
    CHECK_EQ_U64(gtt_error_set(&err, GTT_ERR_IO, -1, NULL), GTT_ERR_IO);
    CHECK(strlen(err.message) > 0);
}

static void test_mkdir_parents(void) {
    const char *dir = test_tmpdir();
    char path[700];
    gtt_error err;

    gtt_error_clear(&err);
    snprintf(path, sizeof(path), "%s/a/b/c/file.bin", dir);
    CHECK(gtt_mkdir_parents(path, &err) == GTT_OK);
    CHECK(test_write_file(path, "x", 1) == 0);
    CHECK(gtt_mkdir_parents(path, &err) == GTT_OK);
    test_rmrf(dir);
}

static void test_dir_collect_follows_file_links(void) {
    /* The app stages a user's selection as links; a link to a file must be
     * collected like the file itself, and a link to a directory must be
     * ignored rather than walked. */
    const char *dir = test_tmpdir();
    char real[700];
    char link[700];
    char dir_link[700];
    char sub[700];
    gtt_file_list list;
    gtt_error err;

    gtt_error_clear(&err);
    snprintf(real, sizeof(real), "%s/track.mp3", dir);
    snprintf(link, sizeof(link), "%s/link.mp3", dir);
    snprintf(sub, sizeof(sub), "%s/Sub", dir);
    snprintf(dir_link, sizeof(dir_link), "%s/SubLink", dir);
    CHECK(test_write_file(real, "abc", 3) == 0);
    CHECK(symlink(real, link) == 0);
    CHECK(gtt_mkdir_parents(sub, &err) == GTT_OK);
    /* Some filesystems refuse directory links; the walk must stay safe
     * either way, so the result is assigned rather than ignored (glibc marks
     * symlink() warn_unused_result, which a void cast does not silence). */
    {
        const int link_rc = symlink(sub, dir_link);
        (void)link_rc;
    }

    gtt_file_list_init(&list);
    CHECK(gtt_dir_collect(dir, &list, &err) == GTT_OK);
    {
        size_t found = 0;
        size_t i;
        for (i = 0; i < list.count; i++) {
            if (strcmp(list.items[i].rel_path, "link.mp3") == 0) {
                found++;
                CHECK_EQ_U64(list.items[i].size, 3);
            }
        }
        CHECK_MSG(found == 1, "a link to a file was not collected");
        /* SubLink must not be descended into: only "link.mp3" and
         * "track.mp3" (and nothing from a walked loop) are listed. */
        CHECK_MSG(list.count <= 3, "%zu entries, the directory link was walked",
                  list.count);
    }
    gtt_file_list_free(&list);
    test_rmrf(dir);
}

TEST_MAIN_BEGIN()
RUN(test_mem_stream_roundtrip);
RUN(test_mem_stream_read_only);
RUN(test_file_stream);
RUN(test_stream_copy_crc);
RUN(test_name_policy);
RUN(test_status_strings);
RUN(test_error_set);
RUN(test_mkdir_parents);
RUN(test_dir_collect_follows_file_links);
TEST_MAIN_END()
