/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_file.h"
#include "gtt/gtt_mem.h"
#include "gtt/gtt_osw.h"
#include "gtt_internal.h"
#include "gtt_test.h"
#include "osw/gtt_audio.h"
#include "support/zip_builder.h"

typedef struct log_counter {
    int warnings;
    int errors;
} log_counter;

static void count_log(void *user, gtt_log_level level, const char *message) {
    log_counter *c = (log_counter *)user;
    (void)message;
    if (level == GTT_LOG_WARNING) {
        c->warnings++;
    } else if (level == GTT_LOG_ERROR) {
        c->errors++;
    }
}

static size_t make_wav(unsigned char *buf, size_t data_len, int channels) {
    uint32_t rate = 44100;
    uint32_t byte_rate = rate * (uint32_t)channels * 2u;
    uint32_t riff_size = (uint32_t)(36 + data_len);
    size_t i;

    memcpy(buf, "RIFF", 4);
    gtt_put_le32(buf + 4, riff_size);
    memcpy(buf + 8, "WAVE", 4);
    memcpy(buf + 12, "fmt ", 4);
    gtt_put_le32(buf + 16, 16);
    gtt_put_le16(buf + 20, 1);
    gtt_put_le16(buf + 22, (uint16_t)channels);
    gtt_put_le32(buf + 24, rate);
    gtt_put_le32(buf + 28, byte_rate);
    gtt_put_le16(buf + 32, (uint16_t)(channels * 2));
    gtt_put_le16(buf + 34, 16);
    memcpy(buf + 36, "data", 4);
    gtt_put_le32(buf + 40, (uint32_t)data_len);
    for (i = 0; i < data_len; i++) {
        buf[44 + i] = (unsigned char)(i & 0xFF);
    }
    return 44 + data_len;
}

static size_t make_mp3(unsigned char *buf, size_t len, int mono) {
    size_t i;
    buf[0] = 0xFF;
    buf[1] = 0xFB; /* MPEG-1 Layer III */
    buf[2] = 0x90; /* 128 kbit/s, 44.1 kHz */
    buf[3] = (unsigned char)(mono ? 0xC0 : 0x00);
    for (i = 4; i < len; i++) {
        buf[i] = (unsigned char)((i * 7) & 0xFF);
    }
    return len;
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

static void test_audio_probe(void) {
    unsigned char wav[44 + 128];
    unsigned char mp3[64];
    unsigned char id3[10 + 16 + 64];
    gtt_audio_info info;
    size_t n;

    n = make_wav(wav, 128, 1);
    gtt_audio_probe(wav, n, "sound_1.wav", &info);
    CHECK_EQ_U64(info.kind, GTT_AUDIO_WAV);
    CHECK_EQ_U64(info.channels, 1);
    CHECK_EQ_U64(info.sample_rate, 44100);

    n = make_wav(wav, 128, 2);
    gtt_audio_probe(wav, n, "sound_2.wav", &info);
    CHECK_EQ_U64(info.kind, GTT_AUDIO_WAV);
    CHECK_EQ_U64(info.channels, 2);

    n = make_mp3(mp3, sizeof(mp3), 1);
    gtt_audio_probe(mp3, n, "track_1.mp3", &info);
    CHECK_EQ_U64(info.kind, GTT_AUDIO_MP3);
    CHECK_EQ_U64(info.channels, 1);
    CHECK_EQ_U64(info.bitrate_kbps, 128);
    CHECK_EQ_U64(info.sample_rate, 44100);
    CHECK_EQ_U64(info.has_id3, 0);

    n = make_mp3(mp3, sizeof(mp3), 0);
    gtt_audio_probe(mp3, n, "track_2.mp3", &info);
    CHECK_EQ_U64(info.channels, 2);

    memset(id3, 0, sizeof(id3));
    memcpy(id3, "ID3", 3);
    id3[3] = 3;
    id3[9] = 16; /* syncsafe tag size: 16 bytes of padding */
    make_mp3(id3 + 10 + 16, 64, 1);
    gtt_audio_probe(id3, sizeof(id3), "track_3.mp3", &info);
    CHECK_EQ_U64(info.kind, GTT_AUDIO_MP3);
    CHECK_EQ_U64(info.has_id3, 1);
    CHECK_EQ_U64(info.channels, 1);

    gtt_audio_probe("garbage", 7, "x.mp3", &info);
    CHECK_EQ_U64(info.kind, GTT_AUDIO_MP3);
    CHECK_EQ_U64(info.channels, 0);
}

static void test_pack_list_unpack(void) {
    const char *dir = test_tmpdir();
    char src[700];
    char osw_path[700];
    char idx_path[700];
    char out_dir[700];
    unsigned char wav[44 + 300];
    unsigned char mp3[400];
    unsigned char stereo[400];
    unsigned char bad[64];
    unsigned char *wav_data;
    unsigned char *mp3_data;
    unsigned char *stereo_data;
    unsigned char *bad_data;
    size_t wav_len;
    size_t mp3_len;
    size_t stereo_len;
    log_counter counter;
    gtt_osw_pack_options popts;
    gtt_osw_unpack_options uopts;
    gtt_stream *osw_s = NULL;
    gtt_stream *idx_s = NULL;
    gtt_osw *osw = NULL;
    gtt_error err;
    size_t i;
    uint64_t expected_offset = 0;

    snprintf(src, sizeof(src), "%s/src", dir);
    snprintf(osw_path, sizeof(osw_path), "%s/GENRL.osw", dir);
    snprintf(idx_path, sizeof(idx_path), "%s/GENRL.osw.idx", dir);
    snprintf(out_dir, sizeof(out_dir), "%s/out", dir);

    wav_len = make_wav(wav, 300, 1);
    mp3_len = make_mp3(mp3, sizeof(mp3), 1);
    stereo_len = make_mp3(stereo, sizeof(stereo), 0);
    memset(bad, 0x00, sizeof(bad));
    wav_data = wav;
    mp3_data = mp3;
    stereo_data = stereo;
    bad_data = bad;

    write_rel(src, "sound_001.wav", wav_data, wav_len);
    write_rel(src, "sound_002.mp3", mp3_data, mp3_len);
    write_rel(src, "sub/track_004.mp3", mp3_data, mp3_len);
    write_rel(src, "track_003.mp3", stereo_data, stereo_len);
    write_rel(src, "sound_bad.mp3", bad_data, sizeof(bad));
    write_rel(src, "notes.txt", "ignore me", 9);

    memset(&counter, 0, sizeof(counter));
    gtt_osw_pack_options_init(&popts);
    popts.log = count_log;
    popts.log_user = &counter;
    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_WRITE_TRUNCATE, &osw_s,
                               &err) == GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_WRITE_TRUNCATE, &idx_s,
                               &err) == GTT_OK);
    CHECK(gtt_osw_pack_dir(src, osw_s, idx_s, &popts, &err) == GTT_OK);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);
    CHECK_MSG(counter.warnings >= 2, "expected warnings, got %d",
              counter.warnings);
    CHECK_EQ_U64(counter.errors, 0);

    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_s, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_s, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open(osw_s, idx_s, &osw, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_osw_layout_of(osw), GTT_OSW_LAYOUT_CONCATENATED);
    CHECK_EQ_U64(gtt_osw_declared_count(osw), 5);
    CHECK_EQ_U64(gtt_osw_count(osw), 5);
    CHECK_STREQ(gtt_osw_entry_at(osw, 0)->name, "sound_001.wav");
    CHECK_STREQ(gtt_osw_entry_at(osw, 1)->name, "sound_002.mp3");
    CHECK_STREQ(gtt_osw_entry_at(osw, 2)->name, "sound_bad.mp3");
    CHECK_STREQ(gtt_osw_entry_at(osw, 3)->name, "sub/track_004.mp3");
    CHECK_STREQ(gtt_osw_entry_at(osw, 4)->name, "track_003.mp3");
    CHECK(gtt_osw_find(osw, "track_003.mp3") != NULL);
    CHECK(gtt_osw_find(osw, "notes.txt") == NULL);

    for (i = 0; i < gtt_osw_count(osw); i++) {
        const gtt_osw_entry *e = gtt_osw_entry_at(osw, i);
        CHECK_EQ_U64(e->offset, expected_offset);
        CHECK_EQ_U64(e->has_crc, 0);
        expected_offset += e->size;
    }
    CHECK_EQ_U64(expected_offset, (uint64_t)test_file_size(osw_path));
    CHECK_EQ_U64(gtt_osw_entry_at(osw, 0)->size, wav_len);
    CHECK_EQ_U64(gtt_osw_entry_at(osw, 1)->size, mp3_len);
    CHECK_EQ_U64(gtt_osw_entry_at(osw, 3)->size, mp3_len);
    CHECK_EQ_U64(gtt_osw_entry_at(osw, 4)->size, stereo_len);
    CHECK_EQ_U64(gtt_osw_entry_at(osw, 2)->size, sizeof(bad));

    gtt_osw_unpack_options_init(&uopts);
    CHECK(gtt_osw_unpack(osw, out_dir, &uopts, &err) == GTT_OK);
    {
        char check_path[900];
        unsigned char *back;
        size_t back_len = 0;
        snprintf(check_path, sizeof(check_path), "%s/sound_001.wav", out_dir);
        back = test_read_file(check_path, &back_len);
        CHECK(back != NULL);
        CHECK_EQ_U64(back_len, wav_len);
        CHECK(memcmp(back, wav_data, wav_len) == 0);
        free(back);
        snprintf(check_path, sizeof(check_path), "%s/sub/track_004.mp3",
                 out_dir);
        back = test_read_file(check_path, &back_len);
        CHECK(back != NULL);
        CHECK_EQ_U64(back_len, mp3_len);
        CHECK(memcmp(back, mp3_data, mp3_len) == 0);
        free(back);
        snprintf(check_path, sizeof(check_path), "%s/track_003.mp3", out_dir);
        back = test_read_file(check_path, &back_len);
        CHECK(back != NULL);
        CHECK_EQ_U64(back_len, stereo_len);
        CHECK(memcmp(back, stereo_data, stereo_len) == 0);
        free(back);
    }

    /* Existing files are refused unless overwrite is requested. */
    CHECK(gtt_osw_unpack(osw, out_dir, &uopts, &err) == GTT_ERR_EXISTS);
    uopts.overwrite = 1;
    CHECK(gtt_osw_unpack(osw, out_dir, &uopts, &err) == GTT_OK);

    /* Independent check of the index bytes against the parsed entries. */
    {
        size_t idx_len = 0;
        unsigned char *idx = test_read_file(idx_path, &idx_len);
        size_t pos = 4;
        uint32_t count;
        CHECK(idx != NULL);
        count = gtt_le32(idx);
        CHECK_EQ_U64(count, 5);
        for (i = 0; i < count; i++) {
            uint32_t off = gtt_le32(idx + pos);
            uint32_t sz = gtt_le32(idx + pos + 4);
            uint16_t nl = gtt_le16(idx + pos + 8);
            const gtt_osw_entry *e = gtt_osw_entry_at(osw, i);
            CHECK(e != NULL);
            CHECK(pos + 10 + nl <= idx_len);
            CHECK_EQ_U64(off, e->offset);
            CHECK_EQ_U64(sz, e->size);
            CHECK_EQ_U64(nl, strlen(e->name));
            CHECK(memcmp(idx + pos + 10, e->name, nl) == 0);
            pos += 10 + nl;
        }
        CHECK_EQ_U64(pos, idx_len);
        free(idx);
    }

    gtt_osw_close(osw);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);
    test_rmrf(dir);
}

static void test_store_zip_osw(void) {
    const char *dir = test_tmpdir();
    char osw_path[700];
    char idx_path[700];
    unsigned char data_a[256];
    unsigned char data_b[512];
    zb_entry entries[2];
    uint64_t offsets[2];
    FILE *f;
    unsigned char rec[10];
    unsigned char count_raw[4];
    gtt_stream *osw_s = NULL;
    gtt_stream *idx_s = NULL;
    gtt_osw *osw = NULL;
    gtt_error err;
    snprintf(osw_path, sizeof(osw_path), "%s/GENRL.osw", dir);
    snprintf(idx_path, sizeof(idx_path), "%s/GENRL.osw.idx", dir);
    {
        size_t i;
        for (i = 0; i < sizeof(data_a); i++) {
            data_a[i] = (unsigned char)(i * 3 + 1);
        }
        for (i = 0; i < sizeof(data_b); i++) {
            data_b[i] = (unsigned char)(i * 5 + 7);
        }
    }
    memset(entries, 0, sizeof(entries));
    entries[0].name = "sound_a.mp3";
    entries[0].data = data_a;
    entries[0].size = sizeof(data_a);
    entries[1].name = "sound_b.wav";
    entries[1].data = data_b;
    entries[1].size = sizeof(data_b);
    CHECK(zb_write(osw_path, entries, 2, NULL, 0, offsets) == 0);

    f = fopen(idx_path, "wb");
    CHECK(f != NULL);
    gtt_put_le32(count_raw, 2);
    CHECK(fwrite(count_raw, 1, 4, f) == 4);
    {
        size_t i;
        for (i = 0; i < 2; i++) {
            size_t name_len = strlen(entries[i].name);
            gtt_put_le32(rec, (uint32_t)offsets[i]);
            gtt_put_le32(rec + 4, (uint32_t)entries[i].size);
            gtt_put_le16(rec + 8, (uint16_t)name_len);
            CHECK(fwrite(rec, 1, 10, f) == 10);
            CHECK(fwrite(entries[i].name, 1, name_len, f) == name_len);
        }
    }
    CHECK(fclose(f) == 0);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_s, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_s, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open(osw_s, idx_s, &osw, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_osw_layout_of(osw), GTT_OSW_LAYOUT_STORE_ZIP);
    CHECK_EQ_U64(gtt_osw_count(osw), 2);
    CHECK_EQ_U64(gtt_osw_entry_at(osw, 0)->has_crc, 1);
    CHECK_EQ_U64(gtt_osw_entry_at(osw, 0)->offset, offsets[0]);

    {
        gtt_stream *mem = NULL;
        const unsigned char *view;
        size_t size = 0;
        CHECK(gtt_mem_stream_new(&mem, &err) == GTT_OK);
        CHECK(gtt_osw_extract(osw, gtt_osw_entry_at(osw, 1), mem, &err) ==
              GTT_OK);
        view = gtt_mem_stream_data(mem, &size);
        CHECK_EQ_U64(size, sizeof(data_b));
        CHECK(memcmp(view, data_b, sizeof(data_b)) == 0);
        gtt_stream_close(mem);
    }

    gtt_osw_close(osw);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);

    /* Corrupting a payload must be caught by the ZIP CRC. */
    {
        unsigned char byte = 0x00;
        FILE *patch = fopen(osw_path, "r+b");
        CHECK(patch != NULL);
        CHECK(fseek(patch, (long)offsets[0], SEEK_SET) == 0);
        CHECK(fwrite(&byte, 1, 1, patch) == 1);
        CHECK(fclose(patch) == 0);
    }
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_s, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_s, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open(osw_s, idx_s, &osw, &err) == GTT_OK);
    {
        gtt_stream *mem = NULL;
        CHECK(gtt_mem_stream_new(&mem, &err) == GTT_OK);
        CHECK(gtt_osw_extract(osw, gtt_osw_entry_at(osw, 0), mem, &err) ==
              GTT_ERR_CRC);
        gtt_stream_close(mem);
    }
    gtt_osw_close(osw);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);
    test_rmrf(dir);
}

static void write_idx(const char *path, const unsigned char *bytes,
                      size_t len) {
    CHECK(test_write_file(path, bytes, len) == 0);
}

static void test_malformed_index(void) {
    const char *dir = test_tmpdir();
    char osw_path[700];
    char idx_path[700];
    unsigned char payload[16];
    gtt_stream *osw_s = NULL;
    gtt_stream *idx_s = NULL;
    gtt_osw *osw = NULL;
    gtt_error err;
    unsigned char idx[64];
    size_t n;

    snprintf(osw_path, sizeof(osw_path), "%s/a.osw", dir);
    snprintf(idx_path, sizeof(idx_path), "%s/a.osw.idx", dir);
    memset(payload, 0x5A, sizeof(payload));
    CHECK(test_write_file(osw_path, payload, sizeof(payload)) == 0);
    gtt_error_clear(&err);

    /* Truncated record header. */
    gtt_put_le32(idx, 1);
    memset(idx + 4, 0, 5);
    write_idx(idx_path, idx, 9);
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_s, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_s, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open(osw_s, idx_s, &osw, &err) == GTT_ERR_TRUNCATED);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);

    /* Zero-length name. */
    gtt_put_le32(idx, 1);
    gtt_put_le32(idx + 4, 0);
    gtt_put_le32(idx + 8, 4);
    gtt_put_le16(idx + 12, 0);
    write_idx(idx_path, idx, 14);
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_s, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_s, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open(osw_s, idx_s, &osw, &err) == GTT_ERR_NAME);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);

    /* Payload outside the .osw. */
    gtt_put_le32(idx, 1);
    gtt_put_le32(idx + 4, 8);
    gtt_put_le32(idx + 8, 100);
    gtt_put_le16(idx + 12, 4);
    memcpy(idx + 14, "a.mp3", 5);
    write_idx(idx_path, idx, 19);
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_s, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_s, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open(osw_s, idx_s, &osw, &err) == GTT_ERR_RANGE);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);

    /* Path traversal. */
    gtt_put_le32(idx, 1);
    gtt_put_le32(idx + 4, 0);
    gtt_put_le32(idx + 8, 4);
    gtt_put_le16(idx + 12, 9);
    memcpy(idx + 14, "../evil.m", 9);
    write_idx(idx_path, idx, 23);
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_s, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_s, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open(osw_s, idx_s, &osw, &err) == GTT_ERR_NAME);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);

    /* Empty index. */
    write_idx(idx_path, idx, 0);
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_s, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_s, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open(osw_s, idx_s, &osw, &err) == GTT_ERR_TRUNCATED);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);

    /* Declared count larger than the records: tolerated (oswtool warns too). */
    gtt_put_le32(idx, 3);
    gtt_put_le32(idx + 4, 0);
    gtt_put_le32(idx + 8, 4);
    gtt_put_le16(idx + 12, 5);
    memcpy(idx + 14, "a.mp3", 5);
    n = 19;
    write_idx(idx_path, idx, n);
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_s, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_s, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open(osw_s, idx_s, &osw, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_osw_declared_count(osw), 3);
    CHECK_EQ_U64(gtt_osw_count(osw), 1);
    gtt_osw_close(osw);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);

    test_rmrf(dir);
}

static void test_pack_filters_and_empty(void) {
    const char *dir = test_tmpdir();
    char src[700];
    char osw_path[700];
    char idx_path[700];
    unsigned char wav[44 + 64];
    unsigned char mp3[128];
    size_t wav_len;
    size_t mp3_len;
    gtt_osw_pack_options popts;
    gtt_stream *osw_s = NULL;
    gtt_stream *idx_s = NULL;
    gtt_osw *osw = NULL;
    gtt_error err;

    snprintf(src, sizeof(src), "%s/src", dir);
    snprintf(osw_path, sizeof(osw_path), "%s/x.osw", dir);
    snprintf(idx_path, sizeof(idx_path), "%s/x.osw.idx", dir);
    wav_len = make_wav(wav, 64, 1);
    mp3_len = make_mp3(mp3, sizeof(mp3), 1);
    write_rel(src, "sound_1.wav", wav, wav_len);
    write_rel(src, "track_2.mp3", mp3, mp3_len);
    write_rel(src, "other.mp3", mp3, mp3_len);

    /* MP3 disabled: only the WAV survives. */
    gtt_osw_pack_options_init(&popts);
    popts.allow_mp3 = 0;
    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_WRITE_TRUNCATE, &osw_s,
                               &err) == GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_WRITE_TRUNCATE, &idx_s,
                               &err) == GTT_OK);
    CHECK(gtt_osw_pack_dir(src, osw_s, idx_s, &popts, &err) == GTT_OK);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_s, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_s, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open(osw_s, idx_s, &osw, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_osw_count(osw), 1);
    CHECK_STREQ(gtt_osw_entry_at(osw, 0)->name, "sound_1.wav");
    gtt_osw_close(osw);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);

    /* Filter off: all three files. */
    gtt_osw_pack_options_init(&popts);
    popts.game_file_filter = 0;
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_WRITE_TRUNCATE, &osw_s,
                               &err) == GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_WRITE_TRUNCATE, &idx_s,
                               &err) == GTT_OK);
    CHECK(gtt_osw_pack_dir(src, osw_s, idx_s, &popts, &err) == GTT_OK);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_s, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_s, &err) ==
          GTT_OK);
    CHECK(gtt_osw_open(osw_s, idx_s, &osw, &err) == GTT_OK);
    CHECK_EQ_U64(gtt_osw_count(osw), 3);
    CHECK_STREQ(gtt_osw_entry_at(osw, 0)->name, "other.mp3");
    gtt_osw_close(osw);
    gtt_stream_close(osw_s);
    gtt_stream_close(idx_s);

    /* Empty source directory: zero entries, 4-byte index. */
    {
        char empty[700];
        snprintf(empty, sizeof(empty), "%s/empty", dir);
        CHECK(gtt_mkdir(empty, &err) == GTT_OK);
        gtt_osw_pack_options_init(&popts);
        CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_WRITE_TRUNCATE, &osw_s,
                                   &err) == GTT_OK);
        CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_WRITE_TRUNCATE, &idx_s,
                                   &err) == GTT_OK);
        CHECK(gtt_osw_pack_dir(empty, osw_s, idx_s, &popts, &err) == GTT_OK);
        gtt_stream_close(osw_s);
        gtt_stream_close(idx_s);
        CHECK_EQ_U64(test_file_size(osw_path), 0);
        CHECK_EQ_U64(test_file_size(idx_path), 4);
        CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_s, &err) ==
              GTT_OK);
        CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_s, &err) ==
              GTT_OK);
        CHECK(gtt_osw_open(osw_s, idx_s, &osw, &err) == GTT_OK);
        CHECK_EQ_U64(gtt_osw_count(osw), 0);
        gtt_osw_close(osw);
        gtt_stream_close(osw_s);
        gtt_stream_close(idx_s);
    }
    test_rmrf(dir);
}

static void test_missing_files(void) {
    gtt_stream *s = NULL;
    gtt_error err;
    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open("/nonexistent/GENRL.osw", GTT_OPEN_READ, &s,
                               &err) == GTT_ERR_NOT_FOUND);
    CHECK(gtt_osw_open(NULL, NULL, NULL, &err) == GTT_ERR_INVALID_ARGUMENT);
}

TEST_MAIN_BEGIN()
RUN(test_audio_probe);
RUN(test_pack_list_unpack);
RUN(test_store_zip_osw);
RUN(test_malformed_index);
RUN(test_pack_filters_and_empty);
RUN(test_missing_files);
TEST_MAIN_END()
