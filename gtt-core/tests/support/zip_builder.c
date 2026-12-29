/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* Test-only ZIP32 writer: builds STORE archives without any external tool. */

#include "zip_builder.h"

#include <stdio.h>
#include <string.h>

#include "gtt/gtt_crc32.h"

static void put16(unsigned char *p, uint16_t v) {
    p[0] = (unsigned char)(v & 0xFF);
    p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)(v & 0xFF);
    p[1] = (unsigned char)((v >> 8) & 0xFF);
    p[2] = (unsigned char)((v >> 16) & 0xFF);
    p[3] = (unsigned char)((v >> 24) & 0xFF);
}

static int write_bytes(FILE *f, const void *data, size_t size) {
    return size == 0 || fwrite(data, 1, size, f) == size;
}

int zb_write(const char *path, const zb_entry *entries, size_t count,
             const void *prefix, size_t prefix_len, uint64_t *offsets) {
    FILE *f = fopen(path, "wb");
    uint64_t pos = 0;
    uint64_t cd_start;
    size_t i;

    if (f == NULL) {
        return -1;
    }
    if (prefix_len > 0 && !write_bytes(f, prefix, prefix_len)) {
        fclose(f);
        return -1;
    }
    pos = prefix_len;

    for (i = 0; i < count; i++) {
        const zb_entry *e = &entries[i];
        size_t name_len = strlen(e->name);
        unsigned char hdr[30];
        uint32_t crc = gtt_crc32(0, e->data, e->size);

        if (e->bad_crc) {
            crc ^= 0xFFFFFFFFu;
        }
        if (offsets != NULL) {
            offsets[i] = pos + 30 + name_len;
        }
        memset(hdr, 0, sizeof(hdr));
        put32(hdr, 0x04034b50u);
        put16(hdr + 4, 20);
        put16(hdr + 6, e->flags);
        put16(hdr + 8, e->method);
        put16(hdr + 10, 0);
        put16(hdr + 12, 0x21);
        put32(hdr + 14, crc);
        put32(hdr + 18, (uint32_t)e->size);
        put32(hdr + 22, (uint32_t)e->size);
        put16(hdr + 26, (uint16_t)name_len);
        put16(hdr + 28, 0);
        if (!write_bytes(f, hdr, sizeof(hdr)) ||
            !write_bytes(f, e->name, name_len) ||
            !write_bytes(f, e->data, e->size)) {
            fclose(f);
            return -1;
        }
        pos += 30 + name_len + e->size;
    }

    cd_start = pos;
    for (i = 0; i < count; i++) {
        const zb_entry *e = &entries[i];
        size_t name_len = strlen(e->name);
        unsigned char rec[46];
        uint32_t crc = gtt_crc32(0, e->data, e->size);
        uint64_t local = 0;
        size_t j;

        if (e->bad_crc) {
            crc ^= 0xFFFFFFFFu;
        }
        for (j = 0; j < i; j++) {
            local += 30 + strlen(entries[j].name) + entries[j].size;
        }
        memset(rec, 0, sizeof(rec));
        put32(rec, 0x02014b50u);
        put16(rec + 4, 20);
        put16(rec + 6, 20);
        put16(rec + 8, e->flags);
        put16(rec + 10, e->method);
        put16(rec + 12, 0);
        put16(rec + 14, 0x21);
        put32(rec + 16, crc);
        put32(rec + 20, (uint32_t)e->size);
        put32(rec + 24, (uint32_t)e->size);
        put16(rec + 28, (uint16_t)name_len);
        put16(rec + 30, 0);
        put16(rec + 32, 0);
        put16(rec + 34, 0);
        put16(rec + 36, 0);
        put32(rec + 38, 0);
        put32(rec + 42, (uint32_t)local);
        if (!write_bytes(f, rec, sizeof(rec)) ||
            !write_bytes(f, e->name, name_len)) {
            fclose(f);
            return -1;
        }
        pos += 46 + name_len;
    }

    {
        unsigned char eocd[22];
        uint64_t cd_size = pos - cd_start;
        memset(eocd, 0, sizeof(eocd));
        put32(eocd, 0x06054b50u);
        put16(eocd + 4, 0);
        put16(eocd + 6, 0);
        put16(eocd + 8, (uint16_t)count);
        put16(eocd + 10, (uint16_t)count);
        put32(eocd + 12, (uint32_t)cd_size);
        put32(eocd + 16, (uint32_t)(cd_start - prefix_len));
        put16(eocd + 20, 0);
        if (!write_bytes(f, eocd, sizeof(eocd))) {
            fclose(f);
            return -1;
        }
    }
    return fclose(f) == 0 ? 0 : -1;
}

uint64_t zb_expected_compact_size(const zb_entry *entries, size_t count) {
    uint64_t total = 0;
    size_t i;
    for (i = 0; i < count; i++) {
        size_t name_len = strlen(entries[i].name);
        total += 30 + name_len + entries[i].size;
        total += 46 + name_len;
    }
    return total + 22;
}
