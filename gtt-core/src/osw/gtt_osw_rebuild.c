/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Slot-preserving rebuild of a GTA: SA station archive.
 *
 * Vanilla <CODE>.osw files interleave music tracks with DJ speech and jingles.
 * Replacing only the large entries keeps the station structure and the intro /
 * DJ entries intact, so the game still plays it. The output is written in the
 * concatenated layout with a freshly built .osw.idx.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_file.h"
#include "gtt/gtt_id3.h"
#include "gtt/gtt_osw.h"
#include "gtt_internal.h"
#include "gtt_audio.h"
#include "gtt_dir.h"
#include "gtt_osw_internal.h"

#define GTT_OSW_DEFAULT_REPLACE_MIN (800u * 1024u)

static int ends_with_ci(const char *s, const char *suffix) {
    size_t sl = strlen(s);
    size_t tl = strlen(suffix);
    size_t i;
    if (sl < tl) {
        return 0;
    }
    for (i = 0; i < tl; i++) {
        char a = s[sl - tl + i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') {
            a = (char)(a - 'A' + 'a');
        }
        if (b >= 'A' && b <= 'Z') {
            b = (char)(b - 'A' + 'a');
        }
        if (a != b) {
            return 0;
        }
    }
    return 1;
}

static int is_audio_path(const char *rel) {
    return ends_with_ci(rel, ".mp3") || ends_with_ci(rel, ".wav");
}

void gtt_osw_rebuild_options_init(gtt_osw_rebuild_options *opts) {
    if (opts == NULL) {
        return;
    }
    memset(opts, 0, sizeof(*opts));
    opts->replace_min_size = GTT_OSW_DEFAULT_REPLACE_MIN;
    opts->strip_id3 = 1;
    opts->buffer_size = GTT_DEFAULT_BUFFER_SIZE;
}

/* Collects the replacement tracks in deterministic order. */
static gtt_status load_tracks(const char *tracks_dir, gtt_file_list *out,
                              gtt_error *err) {
    size_t i;
    size_t kept = 0;
    gtt_status st;

    gtt_file_list_init(out);
    st = gtt_dir_collect(tracks_dir, out, err);
    if (st != GTT_OK) {
        gtt_file_list_free(out);
        return st;
    }
    gtt_file_list_sort(out);
    for (i = 0; i < out->count; i++) {
        if (!is_audio_path(out->items[i].rel_path)) {
            free(out->items[i].rel_path);
            continue;
        }
        if (kept != i) {
            out->items[kept] = out->items[i];
        }
        kept++;
    }
    out->count = kept;
    if (out->count == 0) {
        gtt_file_list_free(out);
        return gtt_error_set(err, GTT_ERR_NOT_FOUND, -1,
                             "no .mp3 or .wav files in '%s'", tracks_dir);
    }
    return GTT_OK;
}

/* Streams one track (minus ID3 tags) to osw_out. */
static gtt_status write_track(const char *tracks_dir,
                              const gtt_file_item *track,
                              const gtt_osw_rebuild_options *opts,
                              gtt_stream *osw_out, uint8_t *buf,
                              uint32_t *out_size, gtt_error *err) {
    char *full;
    gtt_stream *file = NULL;
    gtt_id3_range range;
    gtt_status st;
    uint64_t size;

    full = (char *)malloc(strlen(tracks_dir) + strlen(track->rel_path) + 2);
    if (full == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    sprintf(full, "%s/%s", tracks_dir, track->rel_path);
    st = gtt_file_stream_open(full, GTT_OPEN_READ, &file, err);
    free(full);
    if (st != GTT_OK) {
        return st;
    }

    memset(&range, 0, sizeof(range));
    range.audio_offset = 0;
    range.audio_size = track->size;
    if (opts->strip_id3) {
        gtt_error scan_err;
        gtt_error_clear(&scan_err);
        st = gtt_id3_scan(file, track->size, &range, &scan_err);
        if (st == GTT_ERR_FORMAT) {
            /* Keep the payload untouched when the tag cannot be parsed. */
            range.audio_offset = 0;
            range.audio_size = track->size;
            st = GTT_OK;
        }
    }
    if (st == GTT_OK) {
        size = range.audio_size;
        if (size > UINT32_MAX) {
            st = gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                               "'%s' is larger than 4 GiB", track->rel_path);
        } else {
            st = gtt_id3_copy_audio(file, osw_out, &range, buf,
                                    opts->buffer_size, err);
            *out_size = (uint32_t)size;
        }
    }
    gtt_stream_close(file);
    return st;
}

gtt_status gtt_osw_rebuild(gtt_osw *src, const char *tracks_dir,
                           gtt_stream *osw_out, gtt_stream *idx_out,
                           const gtt_osw_rebuild_options *opts,
                           uint32_t *out_replaced, gtt_error *err) {
    gtt_osw_rebuild_options defaults;
    gtt_file_list tracks;
    uint8_t *buf = NULL;
    uint32_t offset = 0;
    uint32_t replaced = 0;
    size_t next_track = 0;
    size_t i;
    gtt_status st;

    if (out_replaced != NULL) {
        *out_replaced = 0;
    }
    if (src == NULL || tracks_dir == NULL || osw_out == NULL ||
        idx_out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid rebuild arguments");
    }
    if (osw_out == idx_out) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "the .osw and .idx outputs must differ");
    }
    if (opts == NULL) {
        gtt_osw_rebuild_options_init(&defaults);
        opts = &defaults;
    }
    if (opts->buffer_size == 0) {
        defaults = *opts;
        defaults.buffer_size = GTT_DEFAULT_BUFFER_SIZE;
        opts = &defaults;
    }

    st = load_tracks(tracks_dir, &tracks, err);
    if (st != GTT_OK) {
        return st;
    }
    buf = (uint8_t *)malloc(opts->buffer_size);
    if (buf == NULL) {
        gtt_file_list_free(&tracks);
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }

    st = gtt_stream_seek(osw_out, 0, GTT_SEEK_SET);
    if (st == GTT_OK) {
        st = gtt_stream_seek(idx_out, 0, GTT_SEEK_SET);
    }
    if (st == GTT_OK) {
        uint8_t zero[GTT_OSW_IDX_HEADER] = {0, 0, 0, 0};
        st = gtt_stream_write_all(idx_out, zero, sizeof(zero), err);
    }

    for (i = 0; st == GTT_OK && i < gtt_osw_count(src); i++) {
        const gtt_osw_entry *entry = gtt_osw_entry_at(src, i);
        const char *name;
        uint32_t size = 0;
        size_t name_len;
        uint8_t rec[GTT_OSW_IDX_RECORD];

        if (entry == NULL || entry->name == NULL) {
            st = gtt_error_set(err, GTT_ERR_FORMAT, -1,
                               "archive entry %lu has no name",
                               (unsigned long)i);
            break;
        }
        name = entry->name;
        name_len = strlen(name);
        if (name_len == 0 || name_len > 0xFFFFu) {
            st = gtt_error_set(err, GTT_ERR_NAME, -1,
                               "entry name length %lu is not representable",
                               (unsigned long)name_len);
            break;
        }

        if ((uint64_t)entry->size >= opts->replace_min_size) {
            const gtt_file_item *track = &tracks.items[next_track];
            next_track = (next_track + 1) % tracks.count;
            st = write_track(tracks_dir, track, opts, osw_out, buf, &size,
                             err);
            if (st == GTT_OK) {
                replaced++;
                gtt_log(opts->log, opts->log_user, GTT_LOG_INFO,
                        "slot %s <- %s (%u bytes)", name, track->rel_path,
                        size);
            }
        } else {
            st = gtt_osw_extract(src, entry, osw_out, err);
            size = entry->size;
        }
        if (st != GTT_OK) {
            break;
        }

        gtt_put_le32(rec, offset);
        gtt_put_le32(rec + 4, size);
        gtt_put_le16(rec + 8, (uint16_t)name_len);
        st = gtt_stream_write_all(idx_out, rec, sizeof(rec), err);
        if (st == GTT_OK) {
            st = gtt_stream_write_all(idx_out, name, name_len, err);
        }
        offset += size;
    }
    free(buf);
    gtt_file_list_free(&tracks);
    if (st != GTT_OK) {
        return st;
    }

    {
        uint8_t raw[4];
        gtt_put_le32(raw, (uint32_t)gtt_osw_count(src));
        st = gtt_stream_seek(idx_out, 0, GTT_SEEK_SET);
        if (st == GTT_OK) {
            st = gtt_stream_write_all(idx_out, raw, sizeof(raw), err);
        }
    }
    if (st == GTT_OK) {
        int64_t end = 0;
        st = gtt_stream_seek(idx_out, 0, GTT_SEEK_END);
        if (st == GTT_OK) {
            st = gtt_stream_tell(idx_out, &end);
        }
        if (st == GTT_OK && gtt_stream_set_size(idx_out, end) ==
                               GTT_ERR_UNSUPPORTED) {
            st = GTT_OK;
        }
    }
    if (st == GTT_OK) {
        int64_t end = 0;
        st = gtt_stream_seek(osw_out, 0, GTT_SEEK_END);
        if (st == GTT_OK) {
            st = gtt_stream_tell(osw_out, &end);
        }
        if (st == GTT_OK && gtt_stream_set_size(osw_out, end) ==
                               GTT_ERR_UNSUPPORTED) {
            st = GTT_OK;
        }
    }
    if (st == GTT_OK) {
        st = gtt_stream_flush(osw_out);
    }
    if (st == GTT_OK) {
        st = gtt_stream_flush(idx_out);
    }
    if (st == GTT_OK && out_replaced != NULL) {
        *out_replaced = replaced;
    }
    return st;
}
