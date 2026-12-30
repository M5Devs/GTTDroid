/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * .osw packer. Writes the concatenated layout used by oswtool and by the game:
 * the .osw is the raw audio blobs back to back, the .osw.idx holds a uint32
 * count followed by (offset, size, name length, name) records.
 */

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "gtt/gtt_file.h"
#include "gtt/gtt_id3.h"
#include "gtt/gtt_osw.h"
#include "gtt_internal.h"
#include "gtt_audio.h"
#include "gtt_dir.h"
#include "gtt_osw_internal.h"

#define GTT_OSW_PROBE_BYTES 4096u

static int lower(char c) { return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c; }

static int ends_with_ci(const char *s, const char *suffix) {
    size_t sl = strlen(s);
    size_t tl = strlen(suffix);
    size_t i;
    if (sl < tl) {
        return 0;
    }
    for (i = 0; i < tl; i++) {
        if (lower(s[sl - tl + i]) != lower(suffix[i])) {
            return 0;
        }
    }
    return 1;
}

static const char *basename_of(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash != NULL ? slash + 1 : path;
}

static int starts_with_ci(const char *s, const char *prefix) {
    size_t i;
    for (i = 0; prefix[i] != '\0'; i++) {
        if (lower(s[i]) != lower(prefix[i])) {
            return 0;
        }
        if (s[i] == '\0') {
            return 0;
        }
    }
    return 1;
}

static int is_game_file(const char *rel) {
    const char *base = basename_of(rel);
    return starts_with_ci(base, "sound_") || starts_with_ci(base, "track_");
}

/* 1 = mp3, 2 = wav, 0 = other */
static int audio_kind_of(const char *rel) {
    if (ends_with_ci(rel, ".mp3")) {
        return 1;
    }
    if (ends_with_ci(rel, ".wav")) {
        return 2;
    }
    return 0;
}

void gtt_osw_pack_options_init(gtt_osw_pack_options *opts) {
    if (opts == NULL) {
        return;
    }
    memset(opts, 0, sizeof(*opts));
    opts->game_file_filter = 1;
    opts->allow_mp3 = 1;
    opts->allow_wav = 1;
    opts->strip_id3 = 1;
    opts->buffer_size = GTT_DEFAULT_BUFFER_SIZE;
}

static void warn_file(const gtt_osw_pack_options *opts, const char *rel,
                      const char *what) {
    gtt_log(opts->log, opts->log_user, GTT_LOG_WARNING, "%s: %s", rel, what);
}

static void validate_audio(const gtt_osw_pack_options *opts, const char *rel,
                           const uint8_t *prefix, size_t prefix_len,
                           int expected, int stripped) {
    gtt_audio_info info;
    char msg[256];

    gtt_audio_probe(prefix, prefix_len, rel, &info);
    if (info.kind == GTT_AUDIO_UNKNOWN) {
        warn_file(opts, rel, "no MP3/WAV header found");
        return;
    }
    if (expected == 1 && info.kind != GTT_AUDIO_MP3) {
        warn_file(opts, rel, "extension is .mp3 but the payload is not MP3");
    }
    if (expected == 2 && info.kind != GTT_AUDIO_WAV) {
        warn_file(opts, rel, "extension is .wav but the payload is not WAV");
    }
    if (info.channels != 0 && info.channels != 1) {
        snprintf(msg, sizeof(msg), "is not mono (%d channels); the game only "
                                   "plays mono audio",
                 info.channels);
        warn_file(opts, rel, msg);
    }
    if (info.kind == GTT_AUDIO_MP3 && !info.has_frame) {
        warn_file(opts, rel, "no MP3 frame header found");
    }
    if (info.has_id3 && !stripped) {
        warn_file(opts, rel, "contains an ID3v2 tag; the game expects raw "
                             "frames");
    }
    if (info.kind == GTT_AUDIO_WAV && expected == 2 && !is_game_file(rel)) {
        warn_file(opts, rel, "WAV files are only supported for SFX (sound_*)");
    }
}

static gtt_status pack_one(const gtt_osw_pack_options *opts,
                           const gtt_file_item *item, const char *src_dir,
                           gtt_stream *osw_out, gtt_stream *idx_out,
                           uint32_t *offset, gtt_error *err) {
    char *full = NULL;
    gtt_stream *file = NULL;
    uint8_t prefix[GTT_OSW_PROBE_BYTES];
    size_t prefix_len = 0;
    size_t name_len = strlen(item->rel_path);
    uint8_t rec[GTT_OSW_IDX_RECORD];
    uint8_t *buf = NULL;
    uint64_t payload_offset = 0;
    uint64_t payload_size = item->size;
    int kind = audio_kind_of(item->rel_path);
    int stripped = 0;
    gtt_status st;

    if (item->size > UINT32_MAX) {
        return gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                             "'%s' is larger than 4 GiB", item->rel_path);
    }
    if (name_len == 0 || name_len > 0xFFFFu) {
        return gtt_error_set(err, GTT_ERR_NAME, -1,
                             "entry name length %lu is not representable",
                             (unsigned long)name_len);
    }

    full = (char *)malloc(strlen(src_dir) + name_len + 2);
    if (full == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    sprintf(full, "%s/%s", src_dir, item->rel_path);
    st = gtt_file_stream_open(full, GTT_OPEN_READ, &file, err);
    if (st != GTT_OK) {
        free(full);
        return st;
    }
    free(full);

    /*
     * ID3v2/ID3v1 tags are removed before packing: the game only plays bare
     * MPEG frames. Only the headers are read here; the audio itself is copied
     * with the regular streaming buffer afterwards.
     */
    if (opts->strip_id3 && kind == 1) {
        gtt_id3_range range;
        gtt_error scan_err;
        gtt_error_clear(&scan_err);
        st = gtt_id3_scan(file, item->size, &range, &scan_err);
        if (st == GTT_OK) {
            if (range.leading_bytes > 0 || range.trailing_bytes > 0) {
                char msg[160];
                payload_offset = range.audio_offset;
                payload_size = range.audio_size;
                stripped = 1;
                snprintf(msg, sizeof(msg),
                         "stripped %u bytes of ID3 tags (%u leading, %u "
                         "trailing)",
                         range.leading_bytes + range.trailing_bytes,
                         range.leading_bytes, range.trailing_bytes);
                gtt_log(opts->log, opts->log_user, GTT_LOG_INFO, "%s: %s",
                        item->rel_path, msg);
            }
        } else if (st == GTT_ERR_FORMAT) {
            /* A broken tag is a warning, not a failure: pack what is there. */
            gtt_log(opts->log, opts->log_user, GTT_LOG_WARNING, "%s: %s",
                    item->rel_path, scan_err.message);
        } else {
            gtt_stream_close(file);
            return gtt_error_set(err, st, -1, "cannot inspect the tags of '%s'",
                                 item->rel_path);
        }
    }
    if (payload_size > UINT32_MAX) {
        gtt_stream_close(file);
        return gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                             "'%s' is larger than 4 GiB", item->rel_path);
    }

    st = gtt_stream_seek(file, (int64_t)payload_offset, GTT_SEEK_SET);
    if (st == GTT_OK) {
        st = gtt_stream_read(file, prefix, sizeof(prefix), &prefix_len);
    }
    if (st != GTT_OK) {
        gtt_stream_close(file);
        return gtt_error_set(err, st, -1, "cannot read '%s'", item->rel_path);
    }
    validate_audio(opts, item->rel_path, prefix, prefix_len, kind, stripped);

    st = gtt_stream_seek(file, (int64_t)payload_offset, GTT_SEEK_SET);
    if (st == GTT_OK) {
        buf = (uint8_t *)malloc(opts->buffer_size);
        if (buf == NULL) {
            st = gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                               "out of memory");
        }
    }
    if (st == GTT_OK) {
        st = gtt_stream_copy(file, osw_out, payload_size, buf,
                             opts->buffer_size, NULL, err);
    }
    free(buf);
    gtt_stream_close(file);
    if (st != GTT_OK) {
        return st;
    }
    /* Only publish the index record once the payload is fully in place. */
    gtt_put_le32(rec, *offset);
    gtt_put_le32(rec + 4, (uint32_t)payload_size);
    gtt_put_le16(rec + 8, (uint16_t)name_len);
    st = gtt_stream_write_all(idx_out, rec, sizeof(rec), err);
    if (st == GTT_OK) {
        st = gtt_stream_write_all(idx_out, item->rel_path, name_len, err);
    }
    if (st != GTT_OK) {
        return st;
    }
    *offset += (uint32_t)payload_size;
    return GTT_OK;
}

gtt_status gtt_osw_pack_dir(const char *src_dir, gtt_stream *osw_out,
                            gtt_stream *idx_out,
                            const gtt_osw_pack_options *opts, gtt_error *err) {
    gtt_osw_pack_options defaults;
    gtt_osw_pack_options tuned;
    gtt_file_list files;
    uint32_t offset = 0;
    uint32_t packed = 0;
    uint32_t count_raw;
    size_t i;
    gtt_status st;

    if (src_dir == NULL || osw_out == NULL || idx_out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid pack arguments");
    }
    if (osw_out == idx_out) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "the .osw and .idx outputs must differ");
    }
    if (opts == NULL) {
        gtt_osw_pack_options_init(&defaults);
        opts = &defaults;
    }
    if (opts->buffer_size == 0) {
        tuned = *opts;
        tuned.buffer_size = GTT_DEFAULT_BUFFER_SIZE;
        opts = &tuned;
    }

    gtt_file_list_init(&files);
    st = gtt_dir_collect(src_dir, &files, err);
    if (st != GTT_OK) {
        gtt_file_list_free(&files);
        return st;
    }
    gtt_file_list_sort(&files);

    st = gtt_stream_seek(osw_out, 0, GTT_SEEK_SET);
    if (st == GTT_OK) {
        st = gtt_stream_seek(idx_out, 0, GTT_SEEK_SET);
    }
    if (st == GTT_OK) {
        uint8_t zero[GTT_OSW_IDX_HEADER] = {0, 0, 0, 0};
        st = gtt_stream_write_all(idx_out, zero, sizeof(zero), err);
    }
    for (i = 0; st == GTT_OK && i < files.count; i++) {
        int kind = audio_kind_of(files.items[i].rel_path);
        if (kind == 0) {
            continue;
        }
        if (kind == 1 && !opts->allow_mp3) {
            continue;
        }
        if (kind == 2 && !opts->allow_wav) {
            continue;
        }
        if (opts->game_file_filter && !is_game_file(files.items[i].rel_path)) {
            continue;
        }
        st = pack_one(opts, &files.items[i], src_dir, osw_out, idx_out, &offset,
                      err);
        if (st == GTT_OK) {
            packed++;
        }
    }
    gtt_file_list_free(&files);
    if (st != GTT_OK) {
        return st;
    }

    count_raw = packed;
    st = gtt_stream_seek(idx_out, 0, GTT_SEEK_SET);
    if (st == GTT_OK) {
        uint8_t raw[4];
        gtt_put_le32(raw, count_raw);
        st = gtt_stream_write_all(idx_out, raw, sizeof(raw), err);
    }
    if (st == GTT_OK) {
        int64_t idx_end = 0;
        st = gtt_stream_seek(idx_out, 0, GTT_SEEK_END);
        if (st == GTT_OK) {
            st = gtt_stream_tell(idx_out, &idx_end);
        }
        if (st == GTT_OK && gtt_stream_set_size(idx_out, idx_end) ==
                               GTT_ERR_UNSUPPORTED) {
            st = GTT_OK; /* stream cannot truncate; content is still valid */
        }
    }
    if (st == GTT_OK) {
        int64_t osw_end = 0;
        st = gtt_stream_seek(osw_out, 0, GTT_SEEK_END);
        if (st == GTT_OK) {
            st = gtt_stream_tell(osw_out, &osw_end);
        }
        if (st == GTT_OK && gtt_stream_set_size(osw_out, osw_end) ==
                               GTT_ERR_UNSUPPORTED) {
            st = GTT_OK;
        }
    }
    if (st == GTT_OK) {
        st = gtt_stream_flush(idx_out);
    }
    if (st == GTT_OK) {
        st = gtt_stream_flush(osw_out);
    }
    return st;
}
