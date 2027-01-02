/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * ZIP32 reader: locates the End Of Central Directory record, walks the Central
 * Directory and validates every entry against its Local File Header. The whole
 * Central Directory is never buffered; entries are parsed one record at a time.
 */

#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_zip.h"
#include "gtt_internal.h"
#include "gtt_zip_internal.h"

gtt_status zip_read_at(gtt_zip *zip, uint64_t offset, void *buf, size_t len,
                       gtt_error *err) {
    gtt_status st;
    if (offset > (uint64_t)INT64_MAX) {
        return gtt_error_set(err, GTT_ERR_RANGE, (int64_t)offset,
                             "offset does not fit a stream position");
    }
    st = gtt_stream_seek(zip->stream, (int64_t)offset, GTT_SEEK_SET);
    if (st != GTT_OK) {
        return gtt_error_set(err, st, (int64_t)offset, "seek failed");
    }
    return gtt_stream_read_exact(zip->stream, buf, len, err);
}

gtt_status zip_write_all_at(gtt_zip *zip, uint64_t offset, const void *buf,
                            size_t len, gtt_error *err) {
    gtt_status st;
    if (offset > (uint64_t)INT64_MAX) {
        return gtt_error_set(err, GTT_ERR_RANGE, (int64_t)offset,
                             "offset does not fit a stream position");
    }
    st = gtt_stream_seek(zip->stream, (int64_t)offset, GTT_SEEK_SET);
    if (st != GTT_OK) {
        return gtt_error_set(err, st, (int64_t)offset, "seek failed");
    }
    return gtt_stream_write_all(zip->stream, buf, len, err);
}

static void entry_free(zip_entry *e) {
    free((void *)e->pub.name);
    free(e->extra);
    free(e->comment);
    memset(e, 0, sizeof(*e));
}

static char *zip_name_dup(const uint8_t *raw, size_t len) {
    char *name;
    if (len == 0 || memchr(raw, '\0', len) != NULL) {
        return NULL;
    }
    name = (char *)malloc(len + 1);
    if (name == NULL) {
        return NULL;
    }
    memcpy(name, raw, len);
    name[len] = '\0';
    return name;
}

/*
 * Resolves the 32-bit sentinel fields of a Central Directory record from its
 * 0x0001 extra field. The values appear in this order, and only for the fields
 * that hold 0xFFFFFFFF (offset) / 0xFFFF (disk): uncompressed size, compressed
 * size, local header offset, disk number. Writers do disagree about that, so a
 * field is taken when the sentinel is set *and* the extra is long enough.
 */
static gtt_status apply_zip64_extra(const uint8_t *extra, size_t len,
                                   uint64_t *uncomp, uint64_t *comp,
                                   uint64_t *local_offset, gtt_error *err) {
    size_t pos = 0;

    while (pos + 4 <= len) {
        uint16_t id = gtt_le16(extra + pos);
        uint16_t sz = gtt_le16(extra + pos + 2);
        size_t at = pos + 4;
        size_t end = at + (size_t)sz;
        if (end > len) {
            end = len;
        }
        if (id == GTT_ZIP_EXTRA_ZIP64) {
            uint64_t *slots[3];
            size_t count = 0;
            slots[count++] = *uncomp == 0xFFFFFFFFu ? uncomp : NULL;
            slots[count++] = *comp == 0xFFFFFFFFu ? comp : NULL;
            slots[count++] = *local_offset == 0xFFFFFFFFu ? local_offset : NULL;
            for (size_t i = 0; i < count; i++) {
                if (slots[i] == NULL) {
                    continue;
                }
                if (at + 8 > end) {
                    return gtt_error_set(
                        err, GTT_ERR_TRUNCATED, (int64_t)pos,
                        "ZIP64 extra field is shorter than its offsets");
                }
                *slots[i] = gtt_le64(extra + at);
                at += 8;
            }
            return GTT_OK;
        }
        pos = end;
    }
    if (*uncomp == 0xFFFFFFFFu || *comp == 0xFFFFFFFFu ||
        *local_offset == 0xFFFFFFFFu) {
        return gtt_error_set(err, GTT_ERR_ZIP64, (int64_t)pos,
                             "an entry needs ZIP64 values but carries no "
                             "0x0001 extra field");
    }
    return GTT_OK;
}

/*
 * Reads the ZIP64 end-of-central-directory record located by the locator that
 * sits immediately before the classic EOCD. Only the fields the reader needs
 * are validated: a ZIP64 archive is read-only here, replace/compact refuse it.
 */
static gtt_status parse_eocd64(gtt_zip *zip, uint64_t locator_abs,
                               uint64_t *out_anchor, uint64_t *out_cd_size,
                               uint64_t *out_cd_offset, gtt_error *err,
                               uint32_t *out_total) {
    uint8_t loc[GTT_ZIP_EOCD64_LOCATOR_SIZE];
    uint8_t rec[GTT_ZIP_EOCD64_SIZE];
    uint64_t rec_abs;
    gtt_status st;

    st = zip_read_at(zip, locator_abs, loc, sizeof(loc), err);
    if (st != GTT_OK) {
        return st;
    }
    if (gtt_le32(loc + 4) != 0 || gtt_le32(loc + 16) != 1) {
        return gtt_error_set(err, GTT_ERR_MULTI_DISK, (int64_t)locator_abs,
                             "multi-disk ZIP64 archives are not supported");
    }
    rec_abs = gtt_le64(loc + 8);
    if (rec_abs > (uint64_t)zip->file_size ||
        (uint64_t)zip->file_size - rec_abs < GTT_ZIP_EOCD64_SIZE) {
        return gtt_error_set(err, GTT_ERR_TRUNCATED, (int64_t)rec_abs,
                             "ZIP64 end record lies past end of file");
    }
    st = zip_read_at(zip, rec_abs, rec, sizeof(rec), err);
    if (st != GTT_OK) {
        return st;
    }
    if (gtt_le32(rec) != GTT_ZIP_SIG_EOCD64) {
        return gtt_error_set(err, GTT_ERR_FORMAT, (int64_t)rec_abs,
                             "ZIP64 end record signature is missing");
    }
    if (gtt_le32(rec + 16) != 0 || gtt_le32(rec + 20) != 0) {
        return gtt_error_set(err, GTT_ERR_MULTI_DISK, (int64_t)rec_abs,
                             "multi-disk ZIP64 archives are not supported");
    }
    {
        uint64_t total = gtt_le64(rec + 32);
        if (total > 0xFFFFFFFFu) {
            return gtt_error_set(err, GTT_ERR_UNSUPPORTED, (int64_t)rec_abs,
                                 "archive declares %llu entries",
                                 (unsigned long long)total);
        }
        *out_total = (uint32_t)total;
    }
    *out_anchor = rec_abs;
    *out_cd_size = gtt_le64(rec + 40);
    *out_cd_offset = gtt_le64(rec + 48);
    zip->zip64 = 1;
    return GTT_OK;
}

static gtt_status parse_eocd(gtt_zip *zip, gtt_error *err) {
    uint8_t *tail;
    size_t tail_len;
    size_t i;
    int found = -1;
    uint64_t eocd_abs;
    uint64_t anchor;
    uint64_t cd_size;
    uint64_t cd_offset;
    uint32_t total;
    uint16_t comment_len;
    uint16_t disk_no;
    uint16_t cd_disk;
    int64_t base_signed;

    tail_len = (size_t)((uint64_t)zip->file_size <
                                (uint64_t)(GTT_ZIP_EOCD_SIZE + GTT_ZIP_MAX_COMMENT)
                            ? (uint64_t)zip->file_size
                            : (uint64_t)(GTT_ZIP_EOCD_SIZE + GTT_ZIP_MAX_COMMENT));
    if (tail_len < GTT_ZIP_EOCD_SIZE) {
        return gtt_error_set(err, GTT_ERR_FORMAT, 0,
                             "file is too small to be a ZIP archive");
    }
    tail = (uint8_t *)malloc(tail_len);
    if (tail == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    {
        gtt_status st = zip_read_at(zip, (uint64_t)zip->file_size - tail_len,
                                    tail, tail_len, err);
        if (st != GTT_OK) {
            free(tail);
            return st;
        }
    }
    for (i = tail_len - GTT_ZIP_EOCD_SIZE + 1; i > 0; i--) {
        size_t at = i - 1;
        if (gtt_le32(tail + at) != GTT_ZIP_SIG_EOCD) {
            continue;
        }
        comment_len = gtt_le16(tail + at + 20);
        if (at + GTT_ZIP_EOCD_SIZE + comment_len == tail_len) {
            found = (int)at;
            break;
        }
    }
    if (found < 0) {
        free(tail);
        return gtt_error_set(err, GTT_ERR_FORMAT, -1,
                             "End Of Central Directory record not found");
    }

    eocd_abs = (uint64_t)zip->file_size - tail_len + (uint64_t)found;
    disk_no = gtt_le16(tail + found + 4);
    cd_disk = gtt_le16(tail + found + 6);
    total = gtt_le16(tail + found + 10);
    cd_size = gtt_le32(tail + found + 12);
    cd_offset = gtt_le32(tail + found + 16);
    comment_len = gtt_le16(tail + found + 20);
    anchor = eocd_abs;

    /*
     * A > 4 GiB archive (or any writer that always emits ZIP64) carries a
     * 0x06064b50 record and its 0x07064b50 locator right before the classic
     * EOCD. The classic fields are then either 0xFFFFFFFF placeholders or the
     * low 32 bits, so the locator decides. ARCHIVES IN THE 2-4 GiB RANGE ARE
     * THE COMMON CASE: the offsets still fit 32 bits, but the writer may have
     * switched to ZIP64, and refusing those used to make a 2.46 GiB AIO APK
     * look like it had no station at all.
     */
    if (eocd_abs >= GTT_ZIP_EOCD64_LOCATOR_SIZE) {
        uint8_t sig[4];
        uint64_t locator_abs = eocd_abs - GTT_ZIP_EOCD64_LOCATOR_SIZE;
        gtt_status st = zip_read_at(zip, locator_abs, sig, sizeof(sig), err);
        if (st != GTT_OK) {
            free(tail);
            return st;
        }
        if (gtt_le32(sig) == GTT_ZIP_SIG_EOCD64_LOCATOR) {
            uint64_t z_cd_size = 0;
            uint64_t z_cd_offset = 0;
            uint32_t z_total = 0;
            st = parse_eocd64(zip, locator_abs, &anchor, &z_cd_size,
                              &z_cd_offset, err, &z_total);
            if (st != GTT_OK) {
                /* Those 20 bytes are just the end of the last Central
                 * Directory record: a file name could end with the locator
                 * signature by chance. Refuse only when the classic record
                 * needs ZIP64 (placeholders); otherwise it is authoritative. */
                if (total == 0xFFFFu || cd_size == 0xFFFFFFFFu ||
                    cd_offset == 0xFFFFFFFFu) {
                    free(tail);
                    return st;
                }
                gtt_error_clear(err);
                goto classic_eocd;
            }
            if (!(total == 0xFFFFu || cd_size == 0xFFFFFFFFu ||
                  cd_offset == 0xFFFFFFFFu) &&
                (z_total != total || z_cd_size != cd_size ||
                 z_cd_offset != cd_offset)) {
                free(tail);
                return gtt_error_set(
                    err, GTT_ERR_FORMAT, (int64_t)eocd_abs,
                    "the ZIP64 and classic EOCD records disagree");
            }
            total = z_total;
            cd_size = z_cd_size;
            cd_offset = z_cd_offset;
        } else if (cd_size == 0xFFFFFFFFu || cd_offset == 0xFFFFFFFFu) {
            free(tail);
            return gtt_error_set(
                err, GTT_ERR_ZIP64, (int64_t)eocd_abs,
                "archive declares ZIP64 offsets but has no ZIP64 locator");
        }
    } else if (cd_size == 0xFFFFFFFFu || cd_offset == 0xFFFFFFFFu) {
        free(tail);
        return gtt_error_set(err, GTT_ERR_ZIP64, (int64_t)eocd_abs,
                             "archive declares ZIP64 offsets but has no "
                             "ZIP64 locator");
    }
classic_eocd:
    if (disk_no != 0 || cd_disk != 0) {
        free(tail);
        return gtt_error_set(err, GTT_ERR_MULTI_DISK, (int64_t)eocd_abs,
                             "multi-disk archives are not supported");
    }
    if (zip->zip64 == 0 && gtt_le16(tail + found + 8) != total) {
        free(tail);
        return gtt_error_set(err, GTT_ERR_MULTI_DISK, (int64_t)eocd_abs,
                             "multi-disk archives are not supported");
    }
    if (cd_size > anchor || cd_offset > anchor - cd_size) {
        free(tail);
        return gtt_error_set(err, GTT_ERR_RANGE, (int64_t)eocd_abs,
                             "Central Directory extends past its EOCD");
    }
    base_signed = (int64_t)anchor - (int64_t)cd_size - (int64_t)cd_offset;
    if (base_signed < 0) {
        free(tail);
        return gtt_error_set(err, GTT_ERR_FORMAT, (int64_t)eocd_abs,
                             "inconsistent Central Directory size/offset");
    }
    if (cd_size < GTT_ZIP_CENTRAL_SIZE && total != 0) {
        free(tail);
        return gtt_error_set(err, GTT_ERR_FORMAT, (int64_t)eocd_abs,
                             "entry count does not fit the Central Directory");
    }
    if (total > cd_size / GTT_ZIP_CENTRAL_SIZE) {
        free(tail);
        return gtt_error_set(err, GTT_ERR_FORMAT, (int64_t)eocd_abs,
                             "entry count does not fit the Central Directory");
    }

    zip->base = (uint64_t)base_signed;
    zip->cd_offset = zip->base + cd_offset;
    zip->cd_size = cd_size;
    zip->eocd_offset = eocd_abs;
    zip->total_entries = total;
    zip->disk_no = disk_no;
    zip->cd_disk = cd_disk;
    zip->comment_len = comment_len;
    if (comment_len > 0) {
        zip->comment = (uint8_t *)malloc(comment_len);
        if (zip->comment == NULL) {
            free(tail);
            return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                                 "out of memory");
        }
        memcpy(zip->comment, tail + found + GTT_ZIP_EOCD_SIZE, comment_len);
    }
    free(tail);
    return GTT_OK;
}

static gtt_status push_entry(gtt_zip *zip, zip_entry *e, gtt_error *err) {
    if (zip->count == zip->cap) {
        size_t cap = zip->cap ? zip->cap * 2 : 64;
        zip_entry *items =
            (zip_entry *)realloc(zip->entries, cap * sizeof(*items));
        if (items == NULL) {
            return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                                 "out of memory");
        }
        zip->entries = items;
        zip->cap = cap;
    }
    zip->entries[zip->count++] = *e;
    return GTT_OK;
}

static gtt_status parse_central_directory(gtt_zip *zip, gtt_error *err) {
    uint64_t pos = zip->cd_offset;
    uint64_t cd_end = zip->cd_offset + zip->cd_size;
    uint32_t i;

    for (i = 0; i < zip->total_entries; i++) {
        uint8_t rec[GTT_ZIP_CENTRAL_SIZE];
        uint8_t lfh[GTT_ZIP_LOCAL_SIZE];
        zip_entry e;
        uint16_t name_len;
        uint16_t extra_len;
        uint16_t comment_len;
        uint16_t flags;
        uint16_t method;
        uint64_t comp_size;
        uint64_t uncomp_size;
        uint64_t local_offset;
        uint8_t *name_raw;
        uint64_t data_offset;
        gtt_status st;

        memset(&e, 0, sizeof(e));
        if (pos + GTT_ZIP_CENTRAL_SIZE > cd_end) {
            return gtt_error_set(err, GTT_ERR_TRUNCATED, (int64_t)pos,
                                 "Central Directory entry %u is truncated", i);
        }
        st = zip_read_at(zip, pos, rec, sizeof(rec), err);
        if (st != GTT_OK) {
            return st;
        }
        if (gtt_le32(rec) != GTT_ZIP_SIG_CENTRAL) {
            return gtt_error_set(err, GTT_ERR_FORMAT, (int64_t)pos,
                                 "bad Central Directory signature at entry %u",
                                 i);
        }
        e.version_made = gtt_le16(rec + 4);
        e.version_needed = gtt_le16(rec + 6);
        flags = gtt_le16(rec + 8);
        method = gtt_le16(rec + 10);
        e.pub.mod_time = gtt_le16(rec + 12);
        e.pub.mod_date = gtt_le16(rec + 14);
        e.pub.crc32 = gtt_le32(rec + 16);
        comp_size = gtt_le32(rec + 20);
        uncomp_size = gtt_le32(rec + 24);
        name_len = gtt_le16(rec + 28);
        extra_len = gtt_le16(rec + 30);
        comment_len = gtt_le16(rec + 32);
        e.internal_attr = gtt_le16(rec + 36);
        e.pub.external_attr = gtt_le32(rec + 38);
        local_offset = gtt_le32(rec + 42);

        if (pos + GTT_ZIP_CENTRAL_SIZE + name_len + extra_len + comment_len >
            cd_end) {
            return gtt_error_set(err, GTT_ERR_TRUNCATED, (int64_t)pos,
                                 "Central Directory entry %u overruns the CD",
                                 i);
        }
        name_raw = (uint8_t *)malloc(name_len ? name_len : 1);
        if (name_raw == NULL) {
            return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                                 "out of memory");
        }
        st = zip_read_at(zip, pos + GTT_ZIP_CENTRAL_SIZE, name_raw, name_len,
                         err);
        if (st != GTT_OK) {
            free(name_raw);
            return st;
        }
        e.pub.name = zip_name_dup(name_raw, name_len);
        free(name_raw);
        if (e.pub.name == NULL) {
            return gtt_error_set(err, GTT_ERR_NAME, (int64_t)pos,
                                 "entry %u has an empty or NUL-containing name",
                                 i);
        }
        if (extra_len > 0) {
            e.extra = (uint8_t *)malloc(extra_len);
            if (e.extra == NULL) {
                entry_free(&e);
                return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                                     "out of memory");
            }
            st = zip_read_at(zip, pos + GTT_ZIP_CENTRAL_SIZE + name_len,
                             e.extra, extra_len, err);
            if (st != GTT_OK) {
                entry_free(&e);
                return st;
            }
            e.extra_len = extra_len;
            /* 2-4 GiB archives: a writer may put ZIP64 sizes/offsets in the
             * 0x0001 extra even though plain 32-bit values would fit. */
            st = apply_zip64_extra(e.extra, extra_len, &uncomp_size,
                                   &comp_size, &local_offset, err);
            if (st != GTT_OK) {
                entry_free(&e);
                return st;
            }
        }
        if (comment_len > 0) {
            e.comment = (uint8_t *)malloc(comment_len);
            if (e.comment == NULL) {
                entry_free(&e);
                return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                                     "out of memory");
            }
            st = zip_read_at(zip,
                             pos + GTT_ZIP_CENTRAL_SIZE + name_len + extra_len,
                             e.comment, comment_len, err);
            if (st != GTT_OK) {
                entry_free(&e);
                return st;
            }
            e.comment_len = comment_len;
        }

        /* Cross-check the Local File Header. */
        st = zip_read_at(zip, zip->base + (uint64_t)local_offset, lfh,
                         sizeof(lfh), err);
        if (st != GTT_OK) {
            gtt_status code =
                gtt_error_set(err, GTT_ERR_TRUNCATED, (int64_t)pos,
                              "local header of '%s' is missing", e.pub.name);
            entry_free(&e);
            return code;
        }
        if (gtt_le32(lfh) != GTT_ZIP_SIG_LOCAL) {
            gtt_status code =
                gtt_error_set(err, GTT_ERR_FORMAT,
                              (int64_t)(zip->base + local_offset),
                              "bad local header signature for '%s'",
                              e.pub.name);
            entry_free(&e);
            return code;
        }
        if (gtt_le16(lfh + 26) != name_len) {
            gtt_status code =
                gtt_error_set(err, GTT_ERR_FORMAT,
                              (int64_t)(zip->base + local_offset),
                              "local/CD name length mismatch for '%s'",
                              e.pub.name);
            entry_free(&e);
            return code;
        }
        data_offset = zip->base + local_offset + GTT_ZIP_LOCAL_SIZE +
                      (uint64_t)name_len + (uint64_t)gtt_le16(lfh + 28);
        if (data_offset > (uint64_t)zip->file_size ||
            comp_size > (uint64_t)zip->file_size - data_offset) {
            gtt_status code =
                gtt_error_set(err, GTT_ERR_TRUNCATED, (int64_t)data_offset,
                              "payload of '%s' extends past end of file",
                              e.pub.name);
            entry_free(&e);
            return code;
        }
        if ((flags & GTT_ZIP_FLAG_DATA_DESCRIPTOR) && comp_size == 0 &&
            uncomp_size == 0) {
            gtt_status code =
                gtt_error_set(err, GTT_ERR_UNSUPPORTED, (int64_t)pos,
                              "entry '%s' has no size in its Central "
                              "Directory record",
                              e.pub.name);
            entry_free(&e);
            return code;
        }

        e.pub.flags = flags;
        e.pub.method = method;
        e.pub.compressed_size = comp_size;
        e.pub.uncompressed_size = uncomp_size;
        e.pub.header_offset = zip->base + (uint64_t)local_offset;
        e.pub.data_offset = data_offset;
        e.cd_record_offset = pos;

        st = push_entry(zip, &e, err);
        if (st != GTT_OK) {
            entry_free(&e);
            return st;
        }
        pos += GTT_ZIP_CENTRAL_SIZE + name_len + extra_len + comment_len;
    }
    if (pos > cd_end) {
        return gtt_error_set(err, GTT_ERR_TRUNCATED, (int64_t)pos,
                             "Central Directory overran its declared size");
    }
    return GTT_OK;
}

gtt_status gtt_zip_open(gtt_stream *stream, int writable, gtt_zip **out,
                        gtt_error *err) {
    gtt_zip *zip;
    int64_t size = 0;
    gtt_status st;

    if (stream == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid zip arguments");
    }
    *out = NULL;
    st = gtt_stream_size(stream, &size);
    if (st != GTT_OK) {
        return gtt_error_set(err, GTT_ERR_UNSUPPORTED, -1,
                             "the archive stream must report its size");
    }
    zip = (gtt_zip *)calloc(1, sizeof(*zip));
    if (zip == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    zip->stream = stream;
    zip->writable = writable != 0;
    zip->file_size = size;

    st = parse_eocd(zip, err);
    if (st == GTT_OK) {
        st = parse_central_directory(zip, err);
    }
    if (st != GTT_OK) {
        gtt_zip_close(zip);
        return st;
    }
    zip->append_offset = zip->cd_offset;
    *out = zip;
    return GTT_OK;
}

void gtt_zip_close(gtt_zip *zip) {
    size_t i;
    if (zip == NULL) {
        return;
    }
    for (i = 0; i < zip->count; i++) {
        entry_free(&zip->entries[i]);
    }
    free(zip->entries);
    free(zip->comment);
    free(zip);
}

size_t gtt_zip_count(const gtt_zip *zip) {
    return zip != NULL ? zip->count : 0;
}

const gtt_zip_entry *gtt_zip_entry_at(const gtt_zip *zip, size_t index) {
    if (zip == NULL || index >= zip->count) {
        return NULL;
    }
    return &zip->entries[index].pub;
}

const gtt_zip_entry *gtt_zip_find(const gtt_zip *zip, const char *name) {
    size_t i;
    if (zip == NULL || name == NULL) {
        return NULL;
    }
    for (i = 0; i < zip->count; i++) {
        if (strcmp(zip->entries[i].pub.name, name) == 0) {
            return &zip->entries[i].pub;
        }
    }
    return NULL;
}

int gtt_zip_is_zip64(const gtt_zip *zip) {
    return zip != NULL && zip->zip64;
}

int gtt_zip_is_dirty(const gtt_zip *zip) { return zip != NULL && zip->dirty; }
