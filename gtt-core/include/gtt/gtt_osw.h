/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_OSW_H
#define GTT_OSW_H

#include <stddef.h>
#include <stdint.h>

#include "gtt/gtt.h"
#include "gtt/gtt_audio.h"
#include "gtt/gtt_convert.h"
#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * GTA: San Andreas Mobile audio archives: <name>.osw plus <name>.osw.idx.
 * See docs/OSW_FORMAT.md for the byte-level layout.
 *
 * Two on-disk layouts exist and both are read:
 *   - CONCATENATED: the .osw is the raw audio blobs back to back;
 *   - STORE_ZIP:    the .osw is a ZIP archive with STORE entries, the .idx
 *                   offsets point at the entry payloads.
 * Packing always writes the concatenated layout (what oswtool produces).
 */

typedef enum gtt_osw_layout {
    GTT_OSW_LAYOUT_UNKNOWN = 0,
    GTT_OSW_LAYOUT_CONCATENATED = 1,
    GTT_OSW_LAYOUT_STORE_ZIP = 2
} gtt_osw_layout;

typedef struct gtt_osw gtt_osw;

typedef struct gtt_osw_entry {
    const char *name; /* NUL-terminated, owned by gtt_osw */
    uint64_t offset;  /* payload offset inside the .osw */
    uint32_t size;    /* payload size in bytes */
    uint32_t crc32;   /* valid only when has_crc is non-zero */
    int has_crc;      /* STORE_ZIP archives carry a CRC per entry */
} gtt_osw_entry;

/*
 * Opens an archive. Both streams stay owned by the caller and must outlive the
 * handle. osw must be readable and seekable; idx must be readable.
 */
gtt_status gtt_osw_open(gtt_stream *osw, gtt_stream *idx, gtt_osw **out,
                        gtt_error *err);
void gtt_osw_close(gtt_osw *osw);

/*
 * Opens a bare STORE-ZIP .osw, i.e. a vanilla station file extracted from
 * main.*.obb, which has no companion .osw.idx: entries come from the ZIP
 * central directory. Use gtt_osw_rebuild() on it to write a station archive
 * with a fresh .idx.
 */
gtt_status gtt_osw_open_zip(gtt_stream *osw, gtt_osw **out, gtt_error *err);

gtt_osw_layout gtt_osw_layout_of(const gtt_osw *osw);

/* File count stored in the .idx header (informational; the entry list wins). */
uint32_t gtt_osw_declared_count(const gtt_osw *osw);

size_t gtt_osw_count(const gtt_osw *osw);
const gtt_osw_entry *gtt_osw_entry_at(const gtt_osw *osw, size_t index);
const gtt_osw_entry *gtt_osw_find(const gtt_osw *osw, const char *name);

/*
 * Reads up to len bytes at `offset` inside an entry payload, leaving the stream
 * position unchanged. Used to parse the head of a slot without extracting the
 * tens of megabytes behind it.
 */
gtt_status gtt_osw_read_entry(gtt_osw *osw, const gtt_osw_entry *entry,
                              uint64_t offset, void *buf, size_t len,
                              size_t *out_read, gtt_error *err);

/* Streams one entry to out; verifies the CRC when the archive provides one. */
gtt_status gtt_osw_extract(gtt_osw *osw, const gtt_osw_entry *entry,
                           gtt_stream *out, gtt_error *err);

/*
 * The audio format of a station's music slots, read from the archive: what the
 * game will play the replaced slots at. When it cannot be determined the
 * fallback is mono 32 kHz, the vanilla layout.
 */
typedef struct gtt_osw_profile {
    int found;            /* at least one slot had a parseable MPEG frame */
    int sample_rate;      /* Hz: the mode of the music slots, else 32000 */
    int channels;         /* 1 or 2: the mode of the music slots, else 1 */
    int bitrate_kbps;     /* of the representative slot, 0 when unknown */
    uint32_t slots_seen;  /* entries at or above the size threshold */
    uint32_t slots_parsed;/* of those, entries with a valid MPEG frame */
    uint32_t slots_agreeing; /* slots sharing the reported format */
    const char *slot_name;   /* representative slot, owned by the gtt_osw */
} gtt_osw_profile;

void gtt_osw_profile_init(gtt_osw_profile *profile);

/*
 * Inspects the first MPEG frame of every entry >= min_size (0 -> 800 KiB) and
 * reports the most common (sample_rate, channels). Never guesses: `found` is 0
 * when no slot could be parsed, and the fallback fields stay at mono 32 kHz.
 */
gtt_status gtt_osw_detect_profile(gtt_osw *osw, uint64_t min_size,
                                  gtt_osw_profile *out, gtt_error *err);

typedef struct gtt_osw_pack_options {
    /*
     * 1 (default): only pack sound_* / track_* files, like oswtool does; the
     * game rejects archives with unexpected names.
     */
    int game_file_filter;
    int allow_mp3; /* default 1 */
    int allow_wav; /* default 1 */
    /*
     * 1 (default): remove a leading ID3v2 tag and a trailing ID3v1 trailer
     * while streaming, so the game receives bare MPEG frames.
     */
    int strip_id3;
    uint32_t buffer_size; /* 0 -> GTT_DEFAULT_BUFFER_SIZE */
    gtt_log_fn log;
    void *log_user;
} gtt_osw_pack_options;

void gtt_osw_pack_options_init(gtt_osw_pack_options *opts);

/*
 * Packs every audio file below src_dir into osw_out + idx_out (both empty,
 * writable streams). Files are visited in byte-wise sorted relative-path
 * order, so the output is reproducible. The .idx count field is patched at the
 * end, so a failure leaves a detectable (count 0) archive. A buffer_size of 0
 * selects GTT_DEFAULT_BUFFER_SIZE.
 */
gtt_status gtt_osw_pack_dir(const char *src_dir, gtt_stream *osw_out,
                            gtt_stream *idx_out,
                            const gtt_osw_pack_options *opts, gtt_error *err);

typedef struct gtt_osw_rebuild_options {
    /* Entries at least this large are treated as music and replaced. */
    uint64_t replace_min_size; /* 0 -> 800 KiB */
    int strip_id3;             /* default 1 */
    /*
     * 1 (default): convert each track to the station's slot format, so the
     * game plays it at the right speed and pitch. The target is the detected
     * slot profile; when the archive has no parseable slot the fallback is
     * mono 32 kHz. A track that already matches is copied untouched.
     */
    int match_slot_audio;
    /* 0 -> detect from the source archive (fallback mono 32 kHz). Non-zero
     * forces a format, for a modded APK or a deliberate test. */
    int target_sample_rate;
    int target_channels;
    int bitrate_kbps; /* 0 -> 96 mono / 128 stereo at the target rate */
    /*
     * 1 (default): write each unique track once, even when it fills several
     * music slots; those slots share one (offset, size) pair in the .idx.
     * Without it a single 53 MB track would be duplicated into every slot.
     */
    int dedupe_tracks;
    uint32_t buffer_size; /* 0 -> GTT_DEFAULT_BUFFER_SIZE */
    gtt_log_fn log;
    void *log_user;
} gtt_osw_rebuild_options;

void gtt_osw_rebuild_options_init(gtt_osw_rebuild_options *opts);

/*
 * Rebuilds a station archive for a one-tap install: every entry >=
 * replace_min_size is replaced, round-robin, by the tracks found in
 * tracks_dir (sorted by relative path); smaller entries (DJ speech, jingles)
 * are copied untouched, so the entry count and names stay identical.
 *
 * The result uses the concatenated layout and a matching .osw.idx. *out_replaced
 * receives the number of replaced entries when it is not NULL.
 */
gtt_status gtt_osw_rebuild(gtt_osw *src, const char *tracks_dir,
                           gtt_stream *osw_out, gtt_stream *idx_out,
                           const gtt_osw_rebuild_options *opts,
                           uint32_t *out_replaced, gtt_error *err);

/*
 * Exact size of the archive gtt_osw_rebuild() would produce, without writing
 * anything: what the UI shows as "~68 MB needed" before a single byte is
 * written. Only track headers are read, so this is cheap even for a 50 MB
 * compilation.
 */
typedef struct gtt_osw_rebuild_estimate {
    uint64_t osw_bytes; /* payload bytes of the new .osw */
    uint64_t idx_bytes; /* size of the new .osw.idx */
    uint32_t replaced;  /* music slots that will change */
    uint32_t entries;   /* total slots in the source archive */
    int fits_index;     /* 0 when the result would not fit the 32-bit .idx */
    int target_sample_rate; /* what the slots will play at */
    int target_channels;
    uint32_t converted; /* tracks that will be re-encoded, not copied */
    int approximate;    /* 1: osw_bytes is an estimate of the converted size */
    int profile_found;  /* 1: the target came from the archive, not fallback */
} gtt_osw_rebuild_estimate;

gtt_status gtt_osw_rebuild_estimate_bytes(gtt_osw *src,
                                          const char *tracks_dir,
                                          const gtt_osw_rebuild_options *opts,
                                          gtt_osw_rebuild_estimate *out,
                                          gtt_error *err);

typedef struct gtt_osw_unpack_options {
    int overwrite; /* default 0: existing files yield GTT_ERR_EXISTS */
    gtt_log_fn log;
    void *log_user;
} gtt_osw_unpack_options;

void gtt_osw_unpack_options_init(gtt_osw_unpack_options *opts);

/*
 * Writes every entry below dst_dir. Entry names are validated (no absolute
 * paths, no "..", no drive letters, no backslashes) to prevent zip-slip.
 */
gtt_status gtt_osw_unpack(gtt_osw *osw, const char *dst_dir,
                          const gtt_osw_unpack_options *opts, gtt_error *err);

#ifdef __cplusplus
}
#endif

#endif /* GTT_OSW_H */
