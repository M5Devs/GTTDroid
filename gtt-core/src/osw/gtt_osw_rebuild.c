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
 *
 * Deduplication: a station has 10-20 music slots but a user may supply a single
 * track. Writing it once per slot inflates a 53 MB file to ~860 MB, which is
 * what filled a 1.4 GB phone. With dedupe on (the default) each unique track is
 * written once and every slot that uses it points at the same (offset, size)
 * pair; the .idx is allowed to reference the same payload twice.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_audio.h"
#include "gtt/gtt_convert.h"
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
    opts->dedupe_tracks = 1;
    opts->match_slot_audio = 1;
    opts->buffer_size = GTT_DEFAULT_BUFFER_SIZE;
}

/*
 * Resolves the format the replaced slots will play at: the archive's own slot
 * profile unless the caller forced one, falling back to mono 32 kHz. Filling a
 * gtt_convert_options here keeps the write path and the estimate identical.
 */
static gtt_status resolve_target(gtt_osw *src,
                                 const gtt_osw_rebuild_options *opts,
                                 gtt_convert_options *cv,
                                 gtt_osw_profile *prof, gtt_error *err) {
    gtt_status st = GTT_OK;

    gtt_convert_options_init(cv);
    gtt_osw_profile_init(prof);
    cv->log = opts->log;
    cv->log_user = opts->log_user;
    cv->buffer_size = opts->buffer_size;
    cv->bitrate_kbps = opts->bitrate_kbps;
    if (!opts->match_slot_audio) {
        return GTT_OK;
    }
    if (opts->target_sample_rate <= 0 || opts->target_channels <= 0) {
        st = gtt_osw_detect_profile(src, opts->replace_min_size, prof, err);
        if (st != GTT_OK) {
            return st;
        }
        if (!prof->found) {
            prof->sample_rate = GTT_CONVERT_FALLBACK_RATE;
            prof->channels = GTT_CONVERT_FALLBACK_CHANNELS;
            gtt_log(opts->log, opts->log_user, GTT_LOG_INFO,
                    "no music slot could be parsed; using the %d Hz %d ch "
                    "fallback",
                    prof->sample_rate, prof->channels);
        } else {
            char label[64];
            gtt_audio_format_label(prof->sample_rate, prof->channels, label,
                                   sizeof(label));
            gtt_log(opts->log, opts->log_user, GTT_LOG_INFO,
                    "station slots play %s (%u of %u slots agree)", label,
                    prof->slots_agreeing, prof->slots_parsed);
        }
    }
    cv->target_sample_rate =
        opts->target_sample_rate > 0 ? opts->target_sample_rate
                                     : prof->sample_rate;
    cv->target_channels =
        opts->target_channels > 0 ? opts->target_channels : prof->channels;
    return GTT_OK;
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

static gtt_status open_track(const char *tracks_dir, const gtt_file_item *track,
                             gtt_stream **out, gtt_error *err) {
    char *full;
    gtt_status st;

    full = (char *)malloc(strlen(tracks_dir) + strlen(track->rel_path) + 2);
    if (full == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    sprintf(full, "%s/%s", tracks_dir, track->rel_path);
    st = gtt_file_stream_open(full, GTT_OPEN_READ, out, err);
    free(full);
    return st;
}

/* Payload range of a track after tag stripping; reads headers only. */
static gtt_status track_range(const gtt_file_item *track,
                              const gtt_osw_rebuild_options *opts,
                              gtt_stream *file, gtt_id3_range *range,
                              gtt_error *err) {
    gtt_status st;

    memset(range, 0, sizeof(*range));
    range->audio_offset = 0;
    range->audio_size = track->size;
    if (!opts->strip_id3) {
        return GTT_OK;
    }
    st = gtt_id3_scan(file, track->size, range, err);
    if (st == GTT_ERR_FORMAT) {
        /* Keep the payload untouched when the tag cannot be parsed. */
        gtt_error_clear(err);
        range->audio_offset = 0;
        range->audio_size = track->size;
        return GTT_OK;
    }
    if (st == GTT_OK && range->audio_size > UINT32_MAX) {
        return gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                             "'%s' is larger than 4 GiB", track->rel_path);
    }
    return st;
}

/*
 * A track the converter cannot turn into slot audio must stop the rebuild with
 * the file's name: installing bytes the game cannot decode is what made a
 * track play in slow motion.
 */
static gtt_status check_convertible(const gtt_file_item *track,
                                    const gtt_audio_info *info,
                                    gtt_error *err) {
    if (info->kind != GTT_AUDIO_MP3 && info->kind != GTT_AUDIO_WAV) {
        return gtt_error_set(err, GTT_ERR_FORMAT, -1,
                             "'%s' is a %s file, not MP3 or WAV",
                             track->rel_path, gtt_audio_kind_name(info->kind));
    }
    if (info->kind == GTT_AUDIO_MP3 && !info->has_frame) {
        return gtt_error_set(
            err, GTT_ERR_FORMAT, -1,
            "'%s' has no MPEG frame after %llu bytes of ID3 tag",
            track->rel_path, (unsigned long long)info->id3_bytes);
    }
    return GTT_OK;
}

/* Streams one track (minus ID3 tags) to osw_out, converted when needed. */
static gtt_status write_track(const char *tracks_dir,
                              const gtt_file_item *track,
                              const gtt_osw_rebuild_options *opts,
                              const gtt_convert_options *cv,
                              gtt_stream *osw_out, uint8_t *buf,
                              uint32_t *out_size, int *out_converted,
                              gtt_error *err) {
    gtt_stream *file = NULL;
    gtt_id3_range range;
    gtt_status st;

    *out_converted = 0;
    st = open_track(tracks_dir, track, &file, err);
    if (st != GTT_OK) {
        return st;
    }
    st = track_range(track, opts, file, &range, err);
    if (st == GTT_OK) {
        if (opts->match_slot_audio) {
            gtt_convert_report report;
            st = gtt_convert_stream(file, range.audio_offset,
                                    range.audio_size, osw_out, cv, &report,
                                    NULL, NULL, err);
            if (st == GTT_OK) {
                if (report.output_bytes == 0 || report.output_frames == 0) {
                    st = gtt_error_set(
                        err, GTT_ERR_FORMAT, (int64_t)range.audio_offset,
                        "'%s' converted to an empty stream", track->rel_path);
                } else {
                    *out_size = (uint32_t)report.output_bytes;
                    *out_converted = report.converted;
                }
            } else if (st == GTT_ERR_FORMAT || st == GTT_ERR_UNSUPPORTED ||
                       st == GTT_ERR_TRUNCATED) {
                /* Keep the reason, add which file it belongs to. */
                char reason[GTT_ERROR_MESSAGE_MAX];
                snprintf(reason, sizeof(reason), "%s", err->message);
                st = gtt_error_set(err, st, (int64_t)range.audio_offset,
                                   "'%s': %s", track->rel_path, reason);
            }
        } else {
            st = gtt_id3_copy_audio(file, osw_out, &range, buf,
                                    opts->buffer_size, err);
            *out_size = (uint32_t)range.audio_size;
        }
    }
    gtt_stream_close(file);
    return st;
}

static gtt_status track_size_only(const char *tracks_dir,
                                  const gtt_file_item *track,
                                  const gtt_osw_rebuild_options *opts,
                                  const gtt_convert_options *cv,
                                  uint32_t *out_size, int *out_converted,
                                  int *out_approximate, gtt_error *err) {
    gtt_stream *file = NULL;
    gtt_id3_range range;
    gtt_status st;

    *out_converted = 0;
    *out_approximate = 0;
    st = open_track(tracks_dir, track, &file, err);
    if (st != GTT_OK) {
        return st;
    }
    st = track_range(track, opts, file, &range, err);
    if (st == GTT_OK) {
        if (opts->match_slot_audio) {
            gtt_audio_info info;
            st = gtt_audio_scan_stream(file, range.audio_offset,
                                       range.audio_size, &info, err);
            if (st == GTT_OK) {
                st = check_convertible(track, &info, err);
            }
            if (st == GTT_OK) {
                uint64_t bytes = gtt_convert_estimate_bytes(
                    &info, range.audio_size, cv);
                if (bytes > UINT32_MAX) {
                    st = gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                                       "'%s' converts to more than 4 GiB",
                                       track->rel_path);
                } else {
                    *out_size = (uint32_t)bytes;
                    *out_converted = !gtt_convert_is_passthrough(&info, cv);
                    *out_approximate = *out_converted;
                }
            }
        } else {
            *out_size = (uint32_t)range.audio_size;
        }
    }
    gtt_stream_close(file);
    return st;
}

/* The track used by the n-th replaced slot (round-robin, 0-based). */
static size_t slot_track(size_t replaced_before, size_t track_count) {
    return track_count == 0 ? 0 : replaced_before % track_count;
}

typedef struct track_state {
    uint8_t *written; /* payload already emitted to the .osw */
    uint32_t *offset; /* payload offset, valid when written */
    uint32_t *size;   /* stripped payload size, valid when written */
} track_state;

static void track_state_free(track_state *state) {
    free(state->written);
    free(state->offset);
    free(state->size);
    memset(state, 0, sizeof(*state));
}

static gtt_status track_state_init(track_state *state, size_t count,
                                   gtt_error *err) {
    memset(state, 0, sizeof(*state));
    state->written = (uint8_t *)calloc(count, sizeof(uint8_t));
    state->offset = (uint32_t *)calloc(count, sizeof(uint32_t));
    state->size = (uint32_t *)calloc(count, sizeof(uint32_t));
    if (state->written == NULL || state->offset == NULL ||
        state->size == NULL) {
        track_state_free(state);
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    return GTT_OK;
}

gtt_status gtt_osw_rebuild(gtt_osw *src, const char *tracks_dir,
                           gtt_stream *osw_out, gtt_stream *idx_out,
                           const gtt_osw_rebuild_options *opts,
                           uint32_t *out_replaced, gtt_error *err) {
    gtt_osw_rebuild_options defaults;
    gtt_file_list tracks;
    track_state state;
    gtt_convert_options cv;
    gtt_osw_profile prof;
    uint8_t *buf = NULL;
    uint64_t offset = 0;
    uint32_t replaced = 0;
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

    st = resolve_target(src, opts, &cv, &prof, err);
    if (st != GTT_OK) {
        return st;
    }
    st = load_tracks(tracks_dir, &tracks, err);
    if (st != GTT_OK) {
        return st;
    }
    st = track_state_init(&state, tracks.count, err);
    buf = st == GTT_OK ? (uint8_t *)malloc(opts->buffer_size) : NULL;
    if (st == GTT_OK && buf == NULL) {
        st = gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }

    if (st == GTT_OK) {
        st = gtt_stream_seek(osw_out, 0, GTT_SEEK_SET);
    }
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
        uint32_t slot_offset;
        size_t name_len;
        int converted = 0;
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
            const size_t index = slot_track(replaced, tracks.count);
            const gtt_file_item *track = &tracks.items[index];
            if (opts->dedupe_tracks && state.written[index]) {
                /* Already in the .osw: point this slot at the same bytes. */
                slot_offset = state.offset[index];
                size = state.size[index];
                gtt_log(opts->log, opts->log_user, GTT_LOG_INFO,
                        "slot %s shares %s (%u bytes)", name, track->rel_path,
                        size);
            } else {
                if (offset > UINT32_MAX) {
                    st = gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                                       "the rebuilt archive exceeds 4 GiB");
                    break;
                }
                slot_offset = (uint32_t)offset;
                st = write_track(tracks_dir, track, opts, &cv, osw_out, buf,
                                 &size, &converted, err);
                if (st != GTT_OK) {
                    break;
                }
                state.written[index] = 1;
                state.offset[index] = slot_offset;
                state.size[index] = size;
                offset += size;
                gtt_log(opts->log, opts->log_user, GTT_LOG_INFO,
                        "slot %s <- %s (%u bytes%s)", name, track->rel_path,
                        size, converted ? ", converted" : "");
            }
            replaced++;
        } else {
            if (offset > UINT32_MAX) {
                st = gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                                   "the rebuilt archive exceeds 4 GiB");
                break;
            }
            slot_offset = (uint32_t)offset;
            st = gtt_osw_extract(src, entry, osw_out, err);
            size = entry->size;
            offset += size;
        }
        if (st != GTT_OK) {
            break;
        }

        gtt_put_le32(rec, slot_offset);
        gtt_put_le32(rec + 4, size);
        gtt_put_le16(rec + 8, (uint16_t)name_len);
        st = gtt_stream_write_all(idx_out, rec, sizeof(rec), err);
        if (st == GTT_OK) {
            st = gtt_stream_write_all(idx_out, name, name_len, err);
        }
    }
    free(buf);
    track_state_free(&state);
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
        if (st == GTT_OK &&
            gtt_stream_set_size(idx_out, end) == GTT_ERR_UNSUPPORTED) {
            st = GTT_OK;
        }
    }
    if (st == GTT_OK) {
        int64_t end = 0;
        st = gtt_stream_seek(osw_out, 0, GTT_SEEK_END);
        if (st == GTT_OK) {
            st = gtt_stream_tell(osw_out, &end);
        }
        if (st == GTT_OK &&
            gtt_stream_set_size(osw_out, end) == GTT_ERR_UNSUPPORTED) {
            st = GTT_OK;
        }
    }
    if (st == GTT_OK) {
        st = gtt_stream_flush(osw_out);
    }
    if (st == GTT_OK) {
        st = gtt_stream_flush(idx_out);
    }
    /*
     * A rebuild that replaced nothing writes the vanilla slots back and looks
     * like a success, which is how "applied" could end with the phone still
     * playing the original station. Refuse it: the caller asked to install
     * tracks, and none of them reached the archive.
     */
    if (st == GTT_OK && replaced == 0) {
        st = gtt_error_set(
            err, GTT_ERR_NOT_FOUND, -1,
            "no slot was replaced: every entry is smaller than %llu bytes",
            (unsigned long long)opts->replace_min_size);
    }
    if (st == GTT_OK && out_replaced != NULL) {
        *out_replaced = replaced;
    }
    return st;
}

gtt_status gtt_osw_rebuild_estimate_bytes(gtt_osw *src,
                                          const char *tracks_dir,
                                          const gtt_osw_rebuild_options *opts,
                                          gtt_osw_rebuild_estimate *out,
                                          gtt_error *err) {
    gtt_osw_rebuild_options defaults;
    gtt_file_list tracks;
    track_state state;
    gtt_convert_options cv;
    gtt_osw_profile prof;
    uint64_t osw_bytes = 0;
    uint64_t idx_bytes = GTT_OSW_IDX_HEADER;
    uint32_t replaced = 0;
    uint32_t converted = 0;
    int approximate = 0;
    size_t i;
    gtt_status st;

    if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
    if (src == NULL || tracks_dir == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid estimate arguments");
    }
    if (opts == NULL) {
        gtt_osw_rebuild_options_init(&defaults);
        opts = &defaults;
    }

    st = resolve_target(src, opts, &cv, &prof, err);
    if (st != GTT_OK) {
        return st;
    }
    st = load_tracks(tracks_dir, &tracks, err);
    if (st != GTT_OK) {
        return st;
    }
    st = track_state_init(&state, tracks.count, err);

    for (i = 0; st == GTT_OK && i < gtt_osw_count(src); i++) {
        const gtt_osw_entry *entry = gtt_osw_entry_at(src, i);
        size_t name_len;

        if (entry == NULL || entry->name == NULL) {
            st = gtt_error_set(err, GTT_ERR_FORMAT, -1,
                               "archive entry %lu has no name",
                               (unsigned long)i);
            break;
        }
        name_len = strlen(entry->name);
        idx_bytes += GTT_OSW_IDX_RECORD + name_len;
        if ((uint64_t)entry->size >= opts->replace_min_size) {
            const size_t index = slot_track(replaced, tracks.count);
            if (!(opts->dedupe_tracks && state.written[index])) {
                int is_converted = 0;
                int is_approximate = 0;
                st = track_size_only(tracks_dir, &tracks.items[index], opts,
                                     &cv, &state.size[index], &is_converted,
                                     &is_approximate, err);
                if (st != GTT_OK) {
                    break;
                }
                state.written[index] = 1;
                osw_bytes += state.size[index];
                converted += is_converted ? 1u : 0u;
                approximate = approximate || is_approximate;
            }
            replaced++;
        } else {
            osw_bytes += entry->size;
        }
    }
    track_state_free(&state);
    gtt_file_list_free(&tracks);
    if (st != GTT_OK) {
        return st;
    }

    out->osw_bytes = osw_bytes;
    out->idx_bytes = idx_bytes;
    out->replaced = replaced;
    out->entries = (uint32_t)gtt_osw_count(src);
    out->fits_index = osw_bytes <= UINT32_MAX;
    out->target_sample_rate =
        opts->match_slot_audio ? cv.target_sample_rate : 0;
    out->target_channels = opts->match_slot_audio ? cv.target_channels : 0;
    out->converted = converted;
    out->approximate = approximate;
    out->profile_found = prof.found;
    return GTT_OK;
}
