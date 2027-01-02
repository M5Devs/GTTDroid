/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * DEFLATE extraction: an AIO APK keeps its station archives as assets, and
 * aapt2 deflates everything whose extension is not in its no-compress list
 * (".osw" is not), so a byte-range window cannot reach them. gtt_zip_extract()
 * inflates instead, streaming through a 64 KiB window.
 *
 * The fixture is a raw DEFLATE stream (RFC 1951) produced by zlib level 9 for
 * 512 KiB of one 73-byte unit repeated, i.e. long length-258 matches at
 * distance 73 that cross every 64 KiB flush: the history window has to survive
 * a flush in the middle of an overlapped copy.
 */

#include <stdio.h>
#include <string.h>

#include "gtt/gtt_crc32.h"
#include "gtt/gtt_error.h"
#include "gtt/gtt_file.h"
#include "gtt/gtt_io.h"
#include "gtt/gtt_mem.h"
#include "gtt/gtt_zip.h"
#include "gtt_test.h"

#define PLAIN_SIZE (512u * 1024u)

static const char k_unit[] =
    "0000 GTA SA mobile radio slot payload, streamed through a 64 KiB window. ";

static const unsigned char k_deflated_big[] = {
    237,204,193,9,194,48,20,0,208,85,254,0,34,57,136,247,
    122,241,224,81,23,136,164,216,64,107,164,173,20,183,119,143,
    242,222,0,47,165,148,226,250,232,226,222,197,212,158,117,236,
    99,206,165,182,88,198,182,198,39,255,198,150,203,33,150,117,
    238,243,212,151,88,135,185,125,95,67,228,56,159,226,86,47,
    177,213,119,105,219,49,146,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,
    72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,
    18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,
    68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,34,
    145,72,36,18,137,68,34,145,72,36,18,137,68,34,145,72,
    36,18,137,68,34,145,72,36,18,137,68,34,145,72,36,18,
    137,68,34,145,72,36,18,137,68,34,145,72,36,18,137,68,
    34,145,72,36,18,137,68,162,189,70,127,
};

/* Same bytes the compressor saw: the unit repeated, cut at PLAIN_SIZE. */
static void fill_plain(unsigned char *out, size_t n) {
    size_t unit = sizeof(k_unit) - 1;
    size_t i;
    for (i = 0; i < n; i++) {
        out[i] = (unsigned char)k_unit[i % unit];
    }
}

/*
 * Writes a one-entry ZIP. The Central Directory carries the *uncompressed*
 * SIZE and CRC, as a real archive does for a deflated entry.
 */
static int write_zip(const char *path, const char *name,
                     const unsigned char *payload, unsigned int comp_size,
                     unsigned int uncomp_size, unsigned int crc,
                     unsigned short method) {
    FILE *f = fopen(path, "wb");
    unsigned char hdr[30];
    unsigned char cd[46];
    unsigned char eocd[22];
    size_t name_len = strlen(name);
    uint64_t off = 0;

    if (f == NULL) {
        return -1;
    }
#define PUT16(p, v)                                                            \
    do {                                                                       \
        (p)[0] = (unsigned char)((v) & 0xFFu);                                 \
        (p)[1] = (unsigned char)(((v) >> 8) & 0xFFu);                          \
    } while (0)
#define PUT32(p, v)                                                            \
    do {                                                                       \
        (p)[0] = (unsigned char)((v) & 0xFFu);                                 \
        (p)[1] = (unsigned char)(((v) >> 8) & 0xFFu);                          \
        (p)[2] = (unsigned char)(((v) >> 16) & 0xFFu);                         \
        (p)[3] = (unsigned char)(((v) >> 24) & 0xFFu);                         \
    } while (0)

    memset(hdr, 0, sizeof(hdr));
    PUT32(hdr, 0x04034b50u);
    PUT16(hdr + 4, 20);
    PUT16(hdr + 8, method);
    PUT32(hdr + 14, crc);
    PUT32(hdr + 18, comp_size);
    PUT32(hdr + 22, uncomp_size);
    PUT16(hdr + 26, (unsigned)name_len);
    fwrite(hdr, 1, sizeof(hdr), f);
    fwrite(name, 1, name_len, f);
    fwrite(payload, 1, comp_size, f);
    off = 30u + name_len + comp_size;

    memset(cd, 0, sizeof(cd));
    PUT32(cd, 0x02014b50u);
    PUT16(cd + 4, 20);
    PUT16(cd + 6, 20);
    PUT16(cd + 10, method);
    PUT32(cd + 16, crc);
    PUT32(cd + 20, comp_size);
    PUT32(cd + 24, uncomp_size);
    PUT16(cd + 28, (unsigned)name_len);
    fwrite(cd, 1, sizeof(cd), f);
    fwrite(name, 1, name_len, f);

    memset(eocd, 0, sizeof(eocd));
    PUT32(eocd, 0x06054b50u);
    PUT16(eocd + 8, 1);
    PUT16(eocd + 10, 1);
    PUT32(eocd + 12, (unsigned)(46u + name_len));
    PUT32(eocd + 16, (unsigned)off);
    fwrite(eocd, 1, sizeof(eocd), f);
    fclose(f);
    return 0;
#undef PUT16
#undef PUT32
}

static void test_extract_deflated_512k(void) {
    const char *dir = test_tmpdir();
    char path[512];
    gtt_error err;
    gtt_stream *stream = NULL;
    gtt_stream *sink = NULL;
    gtt_zip *zip = NULL;
    unsigned char *plain;
    const uint8_t *got;
    size_t got_len = 0;
    uint32_t crc;

    plain = (unsigned char *)malloc(PLAIN_SIZE);
    CHECK(plain != NULL);
    if (plain == NULL) {
        return;
    }
    fill_plain(plain, PLAIN_SIZE);
    crc = gtt_crc32(0, plain, PLAIN_SIZE);

    snprintf(path, sizeof(path), "%s/deflate.obb", dir);
    CHECK(write_zip(path, "assets/audio/streams/mh.osw", k_deflated_big,
                    sizeof(k_deflated_big), PLAIN_SIZE, crc, 8) == 0);
    printf("  compressed %u bytes -> %u inflated\n",
           (unsigned)sizeof(k_deflated_big), PLAIN_SIZE);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &stream, &err) == GTT_OK);
    CHECK(gtt_zip_open(stream, 0, &zip, &err) == GTT_OK);
    CHECK(gtt_mem_stream_new(&sink, &err) == GTT_OK);
    CHECK(gtt_zip_extract(zip, "assets/audio/streams/mh.osw", sink, &err) ==
          GTT_OK);
    got = gtt_mem_stream_data(sink, &got_len);
    CHECK_EQ_U64(got_len, PLAIN_SIZE);
    CHECK(got != NULL && got_len == PLAIN_SIZE &&
          memcmp(got, plain, PLAIN_SIZE) == 0);

    gtt_stream_close(sink);
    gtt_zip_close(zip);
    gtt_stream_close(stream);
    free(plain);
}

static void test_corrupt_deflate_is_rejected(void) {
    const char *dir = test_tmpdir();
    char path[512];
    unsigned char broken[sizeof(k_deflated_big)];
    gtt_error err;
    gtt_stream *stream = NULL;
    gtt_stream *sink = NULL;
    gtt_zip *zip = NULL;
    gtt_status st;

    memcpy(broken, k_deflated_big, sizeof(broken));
    /* A length symbol that cannot appear: the header of the block now decodes
     * to garbage. Any non-OK status is fine, a crash or a silent pass is not. */
    broken[40] ^= 0xFF;
    snprintf(path, sizeof(path), "%s/broken.obb", dir);
    CHECK(write_zip(path, "mh.osw", broken, sizeof(broken), PLAIN_SIZE,
                    gtt_crc32(0, broken, sizeof(broken)), 8) == 0);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &stream, &err) == GTT_OK);
    CHECK(gtt_zip_open(stream, 0, &zip, &err) == GTT_OK);
    CHECK(gtt_mem_stream_new(&sink, &err) == GTT_OK);
    st = gtt_zip_extract(zip, "mh.osw", sink, &err);
    CHECK_MSG(st != GTT_OK, "a corrupt DEFLATE stream was accepted");
    printf("  corrupt stream -> status %d (%s)\n", (int)st,
           gtt_status_name(st));
    gtt_stream_close(sink);
    gtt_zip_close(zip);
    gtt_stream_close(stream);
}

static void test_size_mismatch_is_reported(void) {
    const char *dir = test_tmpdir();
    char path[512];
    gtt_error err;
    gtt_stream *stream = NULL;
    gtt_stream *sink = NULL;
    gtt_zip *zip = NULL;
    gtt_status st;

    snprintf(path, sizeof(path), "%s/short.obb", dir);
    /* The stream inflates to 512 KiB; claim 64 KiB in the directory. */
    CHECK(write_zip(path, "mh.osw", k_deflated_big, sizeof(k_deflated_big),
                    64u * 1024u, 0x12345678u, 8) == 0);
    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &stream, &err) == GTT_OK);
    CHECK(gtt_zip_open(stream, 0, &zip, &err) == GTT_OK);
    CHECK(gtt_mem_stream_new(&sink, &err) == GTT_OK);
    st = gtt_zip_extract(zip, "mh.osw", sink, &err);
    CHECK_MSG(st != GTT_OK, "a size mismatch was accepted");
    printf("  wrong size -> status %d (%s)\n", (int)st, gtt_status_name(st));
    gtt_stream_close(sink);
    gtt_zip_close(zip);
    gtt_stream_close(stream);
}

TEST_MAIN_BEGIN()
RUN(test_extract_deflated_512k);
RUN(test_corrupt_deflate_is_rejected);
RUN(test_size_mismatch_is_reported);
TEST_MAIN_END()
