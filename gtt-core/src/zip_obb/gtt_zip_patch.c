/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * ZIP32 in-place patcher. Nothing is extracted: a replacement either overwrites
 * the payload and rewrites the two headers, or appends a fresh Local File
 * Header + payload and rewrites the Central Directory and EOCD.
 */

#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_crc32.h"
#include "gtt/gtt_mem.h"
#include "gtt/gtt_zip.h"
#include "gtt_inflate_internal.h"
#include "gtt_internal.h"
#include "gtt_zip_internal.h"

static void build_local_header(uint8_t out[GTT_ZIP_LOCAL_SIZE],
                               const zip_entry *e, uint32_t crc,
                               uint32_t comp_size, uint32_t uncomp_size,
                               uint16_t name_len) {
    memset(out, 0, GTT_ZIP_LOCAL_SIZE);
    gtt_put_le32(out, GTT_ZIP_SIG_LOCAL);
    gtt_put_le16(out + 4, e->version_needed);
    gtt_put_le16(out + 6, (uint16_t)(e->pub.flags &
                                     ~(uint16_t)GTT_ZIP_FLAG_DATA_DESCRIPTOR));
    gtt_put_le16(out + 8, e->pub.method);
    gtt_put_le16(out + 10, e->pub.mod_time);
    gtt_put_le16(out + 12, e->pub.mod_date);
    gtt_put_le32(out + 14, crc);
    gtt_put_le32(out + 18, comp_size);
    gtt_put_le32(out + 22, uncomp_size);
    gtt_put_le16(out + 26, name_len);
    gtt_put_le16(out + 28, 0); /* extra field length */
}

gtt_status zip_build_central(gtt_buf *buf, const zip_entry *e,
                             uint32_t local_offset, gtt_error *err) {
    size_t name_len = strlen(e->pub.name);
    gtt_status st;

    if (name_len > 0xFFFFu) {
        return gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                             "entry name is too long for ZIP32");
    }
    if (e->pub.compressed_size > 0xFFFFFFFFu ||
        e->pub.uncompressed_size > 0xFFFFFFFFu) {
        return gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                             "entry '%s' exceeds ZIP32 limits", e->pub.name);
    }
    st = gtt_buf_append_u32(buf, GTT_ZIP_SIG_CENTRAL);
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, e->version_made);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, e->version_needed);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(
            buf, (uint16_t)(e->pub.flags & ~(uint16_t)GTT_ZIP_FLAG_DATA_DESCRIPTOR));
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, e->pub.method);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, e->pub.mod_time);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, e->pub.mod_date);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u32(buf, e->pub.crc32);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u32(buf, e->pub.compressed_size);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u32(buf, e->pub.uncompressed_size);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, (uint16_t)name_len);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, e->extra_len);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, e->comment_len);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, 0); /* disk number start */
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, e->internal_attr);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u32(buf, e->pub.external_attr);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u32(buf, local_offset);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append(buf, e->pub.name, name_len);
    }
    if (st == GTT_OK && e->extra_len > 0) {
        st = gtt_buf_append(buf, e->extra, e->extra_len);
    }
    if (st == GTT_OK && e->comment_len > 0) {
        st = gtt_buf_append(buf, e->comment, e->comment_len);
    }
    if (st != GTT_OK) {
        return gtt_error_set(err, st, -1, "cannot build Central Directory");
    }
    return GTT_OK;
}

static gtt_status build_eocd(gtt_buf *buf, uint32_t entries, uint32_t cd_size,
                             uint32_t cd_offset, const uint8_t *comment,
                             uint16_t comment_len) {
    gtt_status st = gtt_buf_append_u32(buf, GTT_ZIP_SIG_EOCD);
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, 0); /* this disk */
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, 0); /* CD start disk */
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, (uint16_t)entries);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, (uint16_t)entries);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u32(buf, cd_size);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u32(buf, cd_offset);
    }
    if (st == GTT_OK) {
        st = gtt_buf_append_u16(buf, comment_len);
    }
    if (st == GTT_OK && comment_len > 0) {
        st = gtt_buf_append(buf, comment, comment_len);
    }
    return st;
}

static zip_entry *find_entry(gtt_zip *zip, const char *name, size_t *out_index) {
    size_t i;
    for (i = 0; i < zip->count; i++) {
        if (strcmp(zip->entries[i].pub.name, name) == 0) {
            if (out_index != NULL) {
                *out_index = i;
            }
            return &zip->entries[i];
        }
    }
    return NULL;
}

static gtt_status patch_in_place(gtt_zip *zip, zip_entry *e, gtt_stream *data,
                                 uint32_t size, uint8_t *buf,
                                 size_t buf_size, gtt_error *err) {
    uint8_t lfh[GTT_ZIP_LOCAL_SIZE];
    uint8_t cd[GTT_ZIP_CENTRAL_SIZE];
    uint32_t crc = 0;
    uint16_t flags;
    gtt_status st;

    st = gtt_stream_seek(zip->stream, (int64_t)e->pub.data_offset,
                         GTT_SEEK_SET);
    if (st != GTT_OK) {
        return gtt_error_set(err, st, (int64_t)e->pub.data_offset,
                             "cannot seek to the payload of '%s'",
                             e->pub.name);
    }
    st = gtt_stream_copy(data, zip->stream, size, buf, buf_size, &crc, err);
    if (st != GTT_OK) {
        return st;
    }

    st = zip_read_at(zip, e->pub.header_offset, lfh, sizeof(lfh), err);
    if (st != GTT_OK) {
        return st;
    }
    if (gtt_le32(lfh) != GTT_ZIP_SIG_LOCAL) {
        return gtt_error_set(err, GTT_ERR_FORMAT,
                             (int64_t)e->pub.header_offset,
                             "bad local header for '%s'", e->pub.name);
    }
    flags = (uint16_t)(gtt_le16(lfh + 6) & ~(uint16_t)GTT_ZIP_FLAG_DATA_DESCRIPTOR);
    gtt_put_le16(lfh + 6, flags);
    gtt_put_le32(lfh + 14, crc);
    gtt_put_le32(lfh + 18, size);
    gtt_put_le32(lfh + 22, size);
    st = zip_write_all_at(zip, e->pub.header_offset, lfh, sizeof(lfh), err);
    if (st != GTT_OK) {
        return st;
    }

    st = zip_read_at(zip, e->cd_record_offset, cd, sizeof(cd), err);
    if (st != GTT_OK) {
        return st;
    }
    if (gtt_le32(cd) != GTT_ZIP_SIG_CENTRAL) {
        return gtt_error_set(err, GTT_ERR_FORMAT, (int64_t)e->cd_record_offset,
                             "bad Central Directory record for '%s'",
                             e->pub.name);
    }
    gtt_put_le16(cd + 8, flags);
    gtt_put_le32(cd + 16, crc);
    gtt_put_le32(cd + 20, size);
    gtt_put_le32(cd + 24, size);
    st = zip_write_all_at(zip, e->cd_record_offset, cd, sizeof(cd), err);
    if (st != GTT_OK) {
        return st;
    }

    e->pub.crc32 = crc;
    e->pub.compressed_size = size;
    e->pub.uncompressed_size = size;
    e->pub.flags = flags;
    return GTT_OK;
}

static gtt_status replace_growing(gtt_zip *zip, zip_entry *e, gtt_stream *data,
                                  uint32_t size, uint8_t *buf,
                                  size_t buf_size, gtt_error *err) {
    size_t name_len = strlen(e->pub.name);
    uint64_t new_header = zip->append_offset;
    uint64_t new_data = new_header + GTT_ZIP_LOCAL_SIZE + name_len;
    uint64_t new_cd = new_data + size;
    uint64_t old_eocd = zip->eocd_offset;
    uint64_t new_end;
    uint32_t crc = 0;
    uint8_t lfh[GTT_ZIP_LOCAL_SIZE];
    gtt_buf cd;
    gtt_buf eocd;
    size_t i;
    gtt_status st;
    uint64_t cd_rel;
    uint64_t header_rel;

    if (name_len > 0xFFFFu) {
        return gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                             "entry name is too long for ZIP32");
    }
    header_rel = new_header - zip->base;
    cd_rel = new_cd - zip->base;
    if (header_rel > UINT32_MAX || cd_rel > UINT32_MAX) {
        return gtt_error_set(err, GTT_ERR_TOO_LARGE, (int64_t)new_cd,
                             "archive would exceed the 4 GiB ZIP32 limit");
    }

    build_local_header(lfh, e, 0, 0, 0, (uint16_t)name_len);
    st = zip_write_all_at(zip, new_header, lfh, sizeof(lfh), err);
    if (st == GTT_OK) {
        st = zip_write_all_at(zip, new_header + GTT_ZIP_LOCAL_SIZE,
                              e->pub.name, name_len, err);
    }
    if (st == GTT_OK) {
        st = gtt_stream_seek(zip->stream, (int64_t)new_data, GTT_SEEK_SET);
    }
    if (st == GTT_OK) {
        st = gtt_stream_copy(data, zip->stream, size, buf, buf_size, &crc, err);
    }
    if (st != GTT_OK) {
        return st;
    }
    build_local_header(lfh, e, crc, size, size, (uint16_t)name_len);
    st = zip_write_all_at(zip, new_header, lfh, sizeof(lfh), err);
    if (st != GTT_OK) {
        return st;
    }

    e->pub.header_offset = new_header;
    e->pub.data_offset = new_data;
    e->pub.crc32 = crc;
    e->pub.compressed_size = size;
    e->pub.uncompressed_size = size;
    e->pub.flags = (uint16_t)(e->pub.flags &
                              ~(uint16_t)GTT_ZIP_FLAG_DATA_DESCRIPTOR);

    gtt_buf_init(&cd);
    gtt_buf_init(&eocd);
    for (i = 0; i < zip->count; i++) {
        uint64_t local_rel = zip->entries[i].pub.header_offset - zip->base;
        uint64_t record_at = new_cd + cd.size;
        if (local_rel > UINT32_MAX) {
            gtt_buf_free(&cd);
            return gtt_error_set(err, GTT_ERR_TOO_LARGE,
                                 (int64_t)zip->entries[i].pub.header_offset,
                                 "local header of '%s' exceeds ZIP32 limits",
                                 zip->entries[i].pub.name);
        }
        st = zip_build_central(&cd, &zip->entries[i], (uint32_t)local_rel, err);
        if (st != GTT_OK) {
            gtt_buf_free(&cd);
            return st;
        }
        zip->entries[i].cd_record_offset = record_at;
    }
    if (cd.size > UINT32_MAX || zip->count > 0xFFFFu) {
        gtt_buf_free(&cd);
        return gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                             "Central Directory exceeds ZIP32 limits");
    }
    st = build_eocd(&eocd, (uint32_t)zip->count, (uint32_t)cd.size,
                    (uint32_t)cd_rel, zip->comment, zip->comment_len);
    if (st != GTT_OK) {
        gtt_buf_free(&cd);
        gtt_buf_free(&eocd);
        return gtt_error_set(err, st, -1, "cannot build EOCD");
    }
    {
        uint64_t cd_size_new = cd.size;
        uint64_t eocd_size = eocd.size;
        st = zip_write_all_at(zip, new_cd, cd.data, cd.size, err);
        new_end = new_cd + cd_size_new;
        if (st == GTT_OK) {
            st = zip_write_all_at(zip, new_end, eocd.data, eocd.size, err);
            new_end += eocd_size;
        }
        gtt_buf_free(&cd);
        gtt_buf_free(&eocd);
        if (st != GTT_OK) {
            return st;
        }
        zip->cd_size = cd_size_new;
        zip->eocd_offset = new_end - eocd_size;
    }

    /*
     * Trailing bytes after the new EOCD would make a backward scan find the
     * stale record first. Truncate when the stream can, otherwise erase the
     * old EOCD signature.
     */
    st = gtt_stream_set_size(zip->stream, (int64_t)new_end);
    if (st == GTT_ERR_UNSUPPORTED) {
        if (old_eocd >= new_end) {
            static const uint8_t zero[4] = {0, 0, 0, 0};
            gtt_status st2 = zip_write_all_at(zip, old_eocd, zero, 4, err);
            if (st2 != GTT_OK) {
                return st2;
            }
        }
    } else if (st != GTT_OK) {
        return gtt_error_set(err, st, (int64_t)new_end,
                             "cannot truncate the archive after appending");
    }

    zip->cd_offset = new_cd;
    zip->append_offset = new_cd;
    zip->file_size = (int64_t)new_end;
    zip->dirty = 1;
    return GTT_OK;
}

gtt_status gtt_zip_replace(gtt_zip *zip, const char *name, gtt_stream *data,
                           int64_t size, gtt_error *err) {
    zip_entry *e;
    uint8_t *buf;
    size_t buf_size;
    gtt_status st;

    if (zip == NULL || name == NULL || data == NULL || size < 0) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid replace arguments");
    }
    if (!zip->writable) {
        return gtt_error_set(err, GTT_ERR_UNSUPPORTED, -1,
                             "the archive was opened read-only");
    }
    if (zip->zip64) {
        return gtt_error_set(err, GTT_ERR_ZIP64, -1,
                             "ZIP64 archives are read-only here; replace and "
                             "compact rewrite 32-bit fields");
    }
    if ((uint64_t)size > UINT32_MAX) {
        return gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                             "payload exceeds the ZIP32 limit");
    }
    e = find_entry(zip, name, NULL);
    if (e == NULL) {
        return gtt_error_set(err, GTT_ERR_NOT_FOUND, -1,
                             "entry '%s' does not exist", name);
    }
    if (e->pub.flags & GTT_ZIP_FLAG_ENCRYPTED) {
        return gtt_error_set(err, GTT_ERR_ENCRYPTED, -1,
                             "entry '%s' is encrypted", name);
    }
    if (e->pub.method != GTT_ZIP_METHOD_STORE) {
        return gtt_error_set(err, GTT_ERR_COMPRESSED, -1,
                             "entry '%s' is not STORE-compressed (method %u)",
                             name, (unsigned)e->pub.method);
    }

    buf_size = GTT_DEFAULT_BUFFER_SIZE;
    buf = (uint8_t *)malloc(buf_size);
    if (buf == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    if ((uint64_t)size <= (uint64_t)e->pub.compressed_size) {
        st = patch_in_place(zip, e, data, (uint32_t)size, buf, buf_size, err);
    } else {
        st = replace_growing(zip, e, data, (uint32_t)size, buf, buf_size, err);
    }
    free(buf);
    if (st != GTT_OK) {
        return st;
    }
    zip->dirty = 1;
    return gtt_stream_flush(zip->stream);
}

gtt_status gtt_zip_replace_bytes(gtt_zip *zip, const char *name,
                                 const void *data, size_t size, gtt_error *err) {
    gtt_stream *mem = NULL;
    gtt_status st;

    st = gtt_mem_stream_from(data, size, &mem, err);
    if (st != GTT_OK) {
        return st;
    }
    st = gtt_zip_replace(zip, name, mem, (int64_t)size, err);
    gtt_stream_close(mem);
    return st;
}

gtt_status gtt_zip_extract(gtt_zip *zip, const char *name, gtt_stream *out,
                           gtt_error *err) {
    const zip_entry *e;
    uint8_t *buf;
    uint32_t crc = 0;
    gtt_status st;

    if (zip == NULL || name == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid extract arguments");
    }
    e = find_entry(zip, name, NULL);
    if (e == NULL) {
        return gtt_error_set(err, GTT_ERR_NOT_FOUND, -1,
                             "entry '%s' does not exist", name);
    }
    if (e->pub.flags & GTT_ZIP_FLAG_ENCRYPTED) {
        return gtt_error_set(err, GTT_ERR_ENCRYPTED, -1,
                             "entry '%s' is encrypted", name);
    }
    if (e->pub.method != GTT_ZIP_METHOD_STORE &&
        e->pub.method != GTT_ZIP_METHOD_DEFLATE) {
        return gtt_error_set(err, GTT_ERR_COMPRESSED, -1,
                             "entry '%s' uses unsupported method %u", name,
                             (unsigned)e->pub.method);
    }
    st = gtt_stream_seek(zip->stream, (int64_t)e->pub.data_offset,
                         GTT_SEEK_SET);
    if (st != GTT_OK) {
        return gtt_error_set(err, st, (int64_t)e->pub.data_offset,
                             "seek failed");
    }
    if (e->pub.method == GTT_ZIP_METHOD_DEFLATE) {
        uint64_t written = 0;
        st = gtt_inflate_stream(zip->stream, e->pub.compressed_size, out,
                                &written, &crc, NULL, err);
        if (st != GTT_OK) {
            return st;
        }
        if (written != e->pub.uncompressed_size) {
            return gtt_error_set(
                err, GTT_ERR_CRC, (int64_t)e->pub.data_offset,
                "'%s' inflated to %llu bytes, the Central Directory says "
                "%llu",
                name, (unsigned long long)written,
                (unsigned long long)e->pub.uncompressed_size);
        }
    } else {
        buf = (uint8_t *)malloc(GTT_DEFAULT_BUFFER_SIZE);
        if (buf == NULL) {
            return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                                 "out of memory");
        }
        st = gtt_stream_copy(zip->stream, out, e->pub.compressed_size, buf,
                             GTT_DEFAULT_BUFFER_SIZE, &crc, err);
        free(buf);
        if (st != GTT_OK) {
            return st;
        }
    }
    if (crc != e->pub.crc32) {
        return gtt_error_set(err, GTT_ERR_CRC, (int64_t)e->pub.data_offset,
                             "CRC-32 mismatch for '%s' (stored %08X, got %08X)",
                             name, (unsigned)e->pub.crc32, (unsigned)crc);
    }
    return GTT_OK;
}

gtt_status gtt_zip_compact(gtt_zip *zip, gtt_stream *out, gtt_error *err) {
    uint8_t *buf;
    gtt_buf cd;
    gtt_buf eocd;
    size_t i;
    uint64_t out_pos = 0;
    gtt_status st = GTT_OK;

    if (zip == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid compact arguments");
    }
    if (out == zip->stream) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "compact needs a different output stream");
    }
    if (zip->zip64) {
        return gtt_error_set(err, GTT_ERR_ZIP64, -1,
                             "ZIP64 archives are read-only here");
    }
    if (zip->count > 0xFFFFu) {
        return gtt_error_set(err, GTT_ERR_TOO_LARGE, -1,
                             "too many entries for ZIP32");
    }
    buf = (uint8_t *)malloc(GTT_DEFAULT_BUFFER_SIZE);
    if (buf == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    gtt_buf_init(&cd);
    gtt_buf_init(&eocd);

    st = gtt_stream_seek(out, 0, GTT_SEEK_SET);
    for (i = 0; st == GTT_OK && i < zip->count; i++) {
        zip_entry *e = &zip->entries[i];
        uint8_t lfh[GTT_ZIP_LOCAL_SIZE];
        size_t name_len = strlen(e->pub.name);
        uint32_t local_rel;

        {
            int64_t pos64 = 0;
            st = gtt_stream_tell(out, &pos64);
            if (st != GTT_OK) {
                break;
            }
            out_pos = (uint64_t)pos64;
        }
        if (out_pos > UINT32_MAX || name_len > 0xFFFFu) {
            st = gtt_error_set(err, GTT_ERR_TOO_LARGE, (int64_t)out_pos,
                               "archive exceeds the 4 GiB ZIP32 limit");
            break;
        }
        local_rel = (uint32_t)out_pos;
        build_local_header(lfh, e, e->pub.crc32, e->pub.compressed_size,
                           e->pub.uncompressed_size, (uint16_t)name_len);
        st = gtt_stream_write_all(out, lfh, sizeof(lfh), err);
        if (st == GTT_OK) {
            st = gtt_stream_write_all(out, e->pub.name, name_len, err);
        }
        if (st == GTT_OK) {
            st = gtt_stream_seek(zip->stream, (int64_t)e->pub.data_offset,
                                 GTT_SEEK_SET);
        }
        if (st == GTT_OK) {
            uint32_t check = 0;
            st = gtt_stream_copy(zip->stream, out, e->pub.compressed_size, buf,
                                 GTT_DEFAULT_BUFFER_SIZE, &check, err);
            if (st == GTT_OK && e->pub.method == GTT_ZIP_METHOD_STORE &&
                !(e->pub.flags & GTT_ZIP_FLAG_ENCRYPTED) &&
                check != e->pub.crc32) {
                st = gtt_error_set(err, GTT_ERR_CRC,
                                   (int64_t)e->pub.data_offset,
                                   "CRC-32 mismatch for '%s' while compacting",
                                   e->pub.name);
            }
        }
        if (st == GTT_OK) {
            st = zip_build_central(&cd, e, local_rel, err);
        }
    }
    if (st == GTT_OK) {
        int64_t pos64 = 0;
        st = gtt_stream_tell(out, &pos64);
        out_pos = (uint64_t)pos64;
    }
    if (st == GTT_OK && (out_pos > UINT32_MAX || cd.size > UINT32_MAX)) {
        st = gtt_error_set(err, GTT_ERR_TOO_LARGE, (int64_t)out_pos,
                           "Central Directory exceeds ZIP32 limits");
    }
    if (st == GTT_OK) {
        st = build_eocd(&eocd, (uint32_t)zip->count, (uint32_t)cd.size,
                        (uint32_t)out_pos, zip->comment, zip->comment_len);
    }
    if (st == GTT_OK) {
        st = gtt_stream_write_all(out, cd.data, cd.size, err);
    }
    if (st == GTT_OK) {
        st = gtt_stream_write_all(out, eocd.data, eocd.size, err);
    }
    if (st == GTT_OK) {
        int64_t end = 0;
        st = gtt_stream_seek(out, 0, GTT_SEEK_END);
        if (st == GTT_OK) {
            st = gtt_stream_tell(out, &end);
        }
        if (st == GTT_OK && gtt_stream_set_size(out, end) ==
                               GTT_ERR_UNSUPPORTED) {
            st = GTT_OK;
        }
    }
    if (st == GTT_OK) {
        st = gtt_stream_flush(out);
    }
    gtt_buf_free(&cd);
    gtt_buf_free(&eocd);
    free(buf);
    return st;
}
