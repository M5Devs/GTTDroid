/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_TEST_H
#define GTT_TEST_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int gtt_test_failures;
extern const char *gtt_test_current;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,  \
                    #cond);                                                  \
            gtt_test_failures++;                                             \
        }                                                                    \
    } while (0)

#define CHECK_MSG(cond, ...)                                                 \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "%s:%d: CHECK failed: %s: ", __FILE__, __LINE__,  \
                    #cond);                                                  \
            fprintf(stderr, __VA_ARGS__);                                    \
            fprintf(stderr, "\n");                                           \
            gtt_test_failures++;                                             \
        }                                                                    \
    } while (0)

#define CHECK_EQ_U64(a, b)                                                   \
    do {                                                                     \
        unsigned long long va_ = (unsigned long long)(a);                    \
        unsigned long long vb_ = (unsigned long long)(b);                    \
        if (va_ != vb_) {                                                    \
            fprintf(stderr, "%s:%d: expected %s == %s (%llu vs %llu)\n",      \
                    __FILE__, __LINE__, #a, #b, va_, vb_);                   \
            gtt_test_failures++;                                             \
        }                                                                    \
    } while (0)

#define CHECK_STREQ(a, b)                                                    \
    do {                                                                     \
        const char *sa_ = (a);                                               \
        const char *sb_ = (b);                                               \
        if (sa_ == NULL || sb_ == NULL || strcmp(sa_, sb_) != 0) {            \
            fprintf(stderr, "%s:%d: expected %s == %s ('%s' vs '%s')\n",      \
                    __FILE__, __LINE__, #a, #b, sa_ ? sa_ : "(null)",         \
                    sb_ ? sb_ : "(null)");                                   \
            gtt_test_failures++;                                             \
        }                                                                    \
    } while (0)

#define RUN(fn)                                                              \
    do {                                                                     \
        printf("[ RUN      ] %s\n", #fn);                                    \
        gtt_test_current = #fn;                                              \
        fn();                                                                \
        printf("[       OK ] %s\n", #fn);                                    \
    } while (0)

#define TEST_MAIN_BEGIN()                                                    \
    int gtt_test_failures = 0;                                               \
    const char *gtt_test_current = "";                                       \
    int main(void) {

#define TEST_MAIN_END()                                                      \
    if (gtt_test_failures != 0) {                                            \
        fprintf(stderr, "%d check(s) failed\n", gtt_test_failures);          \
        return 1;                                                            \
    }                                                                        \
    printf("all tests passed\n");                                            \
    return 0;                                                                \
    }

/* Builds "<tmp>/gtt-test-<pid>-<n>" and creates it. */
const char *test_tmpdir(void);

/* Recursively deletes a directory created by test_tmpdir(). */
void test_rmrf(const char *path);

/* Reads a whole file into a malloc'ed buffer; returns NULL on failure. */
unsigned char *test_read_file(const char *path, size_t *out_size);

/* Writes a whole file; returns 0 on success. */
int test_write_file(const char *path, const void *data, size_t size);

int64_t test_file_size(const char *path);

#endif /* GTT_TEST_H */
