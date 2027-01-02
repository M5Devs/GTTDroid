/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Case- and layout-tolerant lookup of station archives inside an OBB.
 *
 * GTA: SA OBBs from different stores/regions spell the stream directory
 * differently ("audio/STREAMS", "Audio/Streams", "streams", sometimes with
 * backslashes or a wrapper directory). Never match one exact string: compare
 * normalized paths instead. See gtt_zip.h.
 */

#include <stdio.h>
#include <string.h>

#include "gtt/gtt_zip.h"

#define GTT_LOOKUP_MAX_CODE 64

static char lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

/* Lowercases, turns '\' into '/', drops a leading "./" / "/" and collapses
 * repeated separators. The result never exceeds cap-1 characters. */
static void normalize_path(const char *name, char *out, size_t cap) {
    const char *p = name;
    size_t o = 0;

    if (cap == 0) {
        return;
    }
    for (;;) {
        if (*p == '/' || *p == '\\') {
            p++;
            continue;
        }
        if (p[0] == '.' && (p[1] == '/' || p[1] == '\\')) {
            p += 2;
            continue;
        }
        break;
    }
    while (*p != '\0' && o + 1 < cap) {
        char c = *p++;
        if (c == '\\') {
            c = '/';
        }
        c = lower(c);
        if (c == '/' && o > 0 && out[o - 1] == '/') {
            continue;
        }
        out[o++] = c;
    }
    out[o] = '\0';
}

/* True when norm equals suffix or ends with "/" + suffix. */
static int matches_tail(const char *norm, const char *suffix) {
    size_t nl = strlen(norm);
    size_t sl = strlen(suffix);

    if (sl == 0 || nl < sl) {
        return 0;
    }
    if (nl == sl) {
        return strcmp(norm, suffix) == 0;
    }
    if (norm[nl - sl - 1] != '/') {
        return 0;
    }
    return strcmp(norm + nl - sl, suffix) == 0;
}

static int ends_with_ci(const char *norm, const char *suffix) {
    size_t nl = strlen(norm);
    size_t sl = strlen(suffix);
    size_t i;

    if (nl < sl) {
        return 0;
    }
    for (i = 0; i < sl; i++) {
        if (lower(norm[nl - sl + i]) != lower(suffix[i])) {
            return 0;
        }
    }
    return 1;
}

const gtt_zip_entry *gtt_zip_find_station(const gtt_zip *zip, const char *code,
                                          const char *extension) {
    char want[GTT_LOOKUP_MAX_CODE * 2];
    char full[GTT_LOOKUP_MAX_CODE * 3];
    char norm[512];
    size_t count;
    size_t i;
    int tier;

    if (zip == NULL || code == NULL || code[0] == '\0') {
        return NULL;
    }
    if (extension == NULL || extension[0] == '\0') {
        extension = "osw";
    }
    if (strlen(code) >= GTT_LOOKUP_MAX_CODE) {
        return NULL;
    }

    /* "<code>.<ext>" with both parts lowercased, for suffix comparison. */
    {
        size_t o = 0;
        const char *p;
        for (p = code; *p != '\0' && o + 1 < sizeof(want); p++) {
            want[o++] = lower(*p);
        }
        if (o + 1 < sizeof(want)) {
            want[o++] = '.';
        }
        for (p = extension; *p != '\0' && o + 1 < sizeof(want); p++) {
            want[o++] = lower(*p);
        }
        want[o] = '\0';
    }

    count = gtt_zip_count(zip);
    /* tier 1: audio/streams/<code>.<ext>; tier 2: streams/<code>.<ext>;
     * tier 3: a bare <code>.<ext> at the archive root (modded OBBs). */
    for (tier = 1; tier <= 3; tier++) {
        for (i = 0; i < count; i++) {
            const gtt_zip_entry *entry = gtt_zip_entry_at(zip, i);
            if (entry == NULL || entry->name == NULL) {
                continue;
            }
            normalize_path(entry->name, norm, sizeof(norm));
            if (tier == 1) {
                snprintf(full, sizeof(full), "audio/streams/%s", want);
                if (matches_tail(norm, full)) {
                    return entry;
                }
            } else if (tier == 2) {
                snprintf(full, sizeof(full), "streams/%s", want);
                if (matches_tail(norm, full)) {
                    return entry;
                }
            } else if (strcmp(norm, want) == 0) {
                return entry;
            }
        }
    }
    return NULL;
}

size_t gtt_zip_collect_stream_samples(const gtt_zip *zip, const char **out,
                                      size_t cap) {
    char norm[512];
    size_t count;
    size_t i;
    size_t written = 0;
    int pass;

    if (zip == NULL || out == NULL || cap == 0) {
        return 0;
    }
    count = gtt_zip_count(zip);
    /* First every .osw the archive holds, then anything under a streams
     * directory (covers "STREAMS/..." spelled differently). */
    for (pass = 0; pass < 2 && written < cap; pass++) {
        for (i = 0; i < count && written < cap; i++) {
            const gtt_zip_entry *entry = gtt_zip_entry_at(zip, i);
            if (entry == NULL || entry->name == NULL) {
                continue;
            }
            normalize_path(entry->name, norm, sizeof(norm));
            if (pass == 0) {
                if (!ends_with_ci(norm, ".osw")) {
                    continue;
                }
            } else if (strstr(norm, "streams/") == NULL &&
                       strncmp(norm, "streams/", 8) != 0) {
                continue;
            }
            out[written++] = entry->name;
        }
    }
    return written;
}
