/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Reads the format of a station's music slots out of the archive itself.
 *
 * The game plays every slot at the rate and channel count that slot was
 * encoded with, so replacing a 32 kHz mono slot with a 44.1 kHz stereo file
 * makes it play slow and pitched down. Rather than guessing, the first valid
 * MPEG frame of every slot at or above min_size is parsed, and the most common
 * (sample_rate, channels) pair is reported. Only the head of each slot is read
 * (64 KiB), so a 60 MB archive costs a few seeks and no extraction.
 */

#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_audio.h"
#include "gtt/gtt_osw.h"
#include "gtt_internal.h"

#define GTT_OSW_PROFILE_READ (64u * 1024u)
#define GTT_OSW_PROFILE_SLOTS 64u

typedef struct slot_format {
    const char *name;
    int sample_rate;
    int channels;
    int bitrate_kbps;
} slot_format;

void gtt_osw_profile_init(gtt_osw_profile *profile) {
    if (profile == NULL) {
        return;
    }
    memset(profile, 0, sizeof(*profile));
    profile->sample_rate = GTT_CONVERT_FALLBACK_RATE;
    profile->channels = GTT_CONVERT_FALLBACK_CHANNELS;
}

gtt_status gtt_osw_detect_profile(gtt_osw *osw, uint64_t min_size,
                                  gtt_osw_profile *out, gtt_error *err) {
    uint8_t *buf;
    slot_format slots[GTT_OSW_PROFILE_SLOTS];
    size_t slot_count = 0;
    size_t i;
    size_t best_count = 0;
    gtt_status st = GTT_OK;

    if (osw == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid profile arguments");
    }
    gtt_osw_profile_init(out);
    if (min_size == 0) {
        min_size = 800u * 1024u;
    }
    buf = (uint8_t *)malloc(GTT_OSW_PROFILE_READ);
    if (buf == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }

    for (i = 0; i < gtt_osw_count(osw) && slot_count < GTT_OSW_PROFILE_SLOTS;
         i++) {
        const gtt_osw_entry *entry = gtt_osw_entry_at(osw, i);
        gtt_audio_info info;
        size_t got = 0;

        if (entry == NULL || entry->name == NULL ||
            (uint64_t)entry->size < min_size) {
            continue;
        }
        out->slots_seen++;
        st = gtt_osw_read_entry(osw, entry, 0, buf, GTT_OSW_PROFILE_READ, &got,
                                err);
        if (st != GTT_OK) {
            break;
        }
        memset(&info, 0, sizeof(info));
        gtt_audio_probe(buf, got, entry->name, &info);
        if (info.incomplete && (uint64_t)entry->size > info.id3_bytes) {
            /* A slot tagged with cover art: skip the tag and look again. */
            uint64_t rest = (uint64_t)entry->size - info.id3_bytes;
            size_t again = 0;
            st = gtt_osw_read_entry(osw, entry, info.id3_bytes, buf,
                                    rest < GTT_OSW_PROFILE_READ
                                        ? (size_t)rest
                                        : GTT_OSW_PROFILE_READ,
                                    &again, err);
            if (st != GTT_OK) {
                break;
            }
            memset(&info, 0, sizeof(info));
            gtt_audio_probe(buf, again, entry->name, &info);
            info.has_id3 = 1;
        }
        if (!info.has_frame || info.sample_rate <= 0 || info.channels <= 0) {
            continue;
        }
        out->slots_parsed++;
        slots[slot_count].name = entry->name;
        slots[slot_count].sample_rate = info.sample_rate;
        slots[slot_count].channels = info.channels;
        slots[slot_count].bitrate_kbps = info.bitrate_kbps;
        slot_count++;
    }
    free(buf);
    if (st != GTT_OK) {
        return st;
    }

    /* The mode: a station is uniform in practice, but a modded archive may
     * not be, and the majority is what its slots actually play at. */
    for (i = 0; i < slot_count; i++) {
        size_t count = 0;
        size_t j;
        for (j = 0; j < slot_count; j++) {
            if (slots[j].sample_rate == slots[i].sample_rate &&
                slots[j].channels == slots[i].channels) {
                count++;
            }
        }
        if (count > best_count) {
            best_count = count;
            out->sample_rate = slots[i].sample_rate;
            out->channels = slots[i].channels;
            out->bitrate_kbps = slots[i].bitrate_kbps;
            out->slot_name = slots[i].name;
            out->slots_agreeing = (uint32_t)count;
        }
    }
    out->found = best_count > 0 ? 1 : 0;
    return GTT_OK;
}
