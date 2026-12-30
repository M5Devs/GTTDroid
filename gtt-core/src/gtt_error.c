/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "gtt/gtt_error.h"

typedef struct status_info {
    gtt_status code;
    const char *name;
    const char *message;
} status_info;

static const status_info k_status_table[] = {
    {GTT_OK, "GTT_OK", "success"},
    {GTT_ERR_INVALID_ARGUMENT, "GTT_ERR_INVALID_ARGUMENT", "invalid argument"},
    {GTT_ERR_IO, "GTT_ERR_IO", "I/O error"},
    {GTT_ERR_OUT_OF_MEMORY, "GTT_ERR_OUT_OF_MEMORY", "out of memory"},
    {GTT_ERR_NOT_FOUND, "GTT_ERR_NOT_FOUND", "entry not found"},
    {GTT_ERR_EXISTS, "GTT_ERR_EXISTS", "destination already exists"},
    {GTT_ERR_FORMAT, "GTT_ERR_FORMAT", "malformed container"},
    {GTT_ERR_TRUNCATED, "GTT_ERR_TRUNCATED", "container is truncated"},
    {GTT_ERR_UNSUPPORTED, "GTT_ERR_UNSUPPORTED", "unsupported feature"},
    {GTT_ERR_ENCRYPTED, "GTT_ERR_ENCRYPTED", "entry is encrypted"},
    {GTT_ERR_ZIP64, "GTT_ERR_ZIP64", "ZIP64 is not supported"},
    {GTT_ERR_COMPRESSED, "GTT_ERR_COMPRESSED",
     "in-place patch requires a STORE entry"},
    {GTT_ERR_MULTI_DISK, "GTT_ERR_MULTI_DISK", "multi-disk archive is not supported"},
    {GTT_ERR_TOO_LARGE, "GTT_ERR_TOO_LARGE", "value exceeds the on-disk field"},
    {GTT_ERR_RANGE, "GTT_ERR_RANGE", "offset or size outside the container"},
    {GTT_ERR_CRC, "GTT_ERR_CRC", "CRC-32 mismatch"},
    {GTT_ERR_BUFFER_TOO_SMALL, "GTT_ERR_BUFFER_TOO_SMALL", "buffer too small"},
    {GTT_ERR_NAME, "GTT_ERR_NAME", "unsafe or malformed entry name"},
    {GTT_ERR_CANCELLED, "GTT_ERR_CANCELLED", "operation cancelled"},
    {GTT_ERR_NO_SPACE, "GTT_ERR_NO_SPACE",
     "not enough free space on the destination"},
};

const char *gtt_status_name(gtt_status status) {
    size_t i;
    for (i = 0; i < sizeof(k_status_table) / sizeof(k_status_table[0]); i++) {
        if (k_status_table[i].code == status) {
            return k_status_table[i].name;
        }
    }
    return "GTT_ERR_UNKNOWN";
}

const char *gtt_status_message(gtt_status status) {
    size_t i;
    for (i = 0; i < sizeof(k_status_table) / sizeof(k_status_table[0]); i++) {
        if (k_status_table[i].code == status) {
            return k_status_table[i].message;
        }
    }
    return "unknown error";
}

void gtt_error_clear(gtt_error *err) {
    if (err != NULL) {
        err->code = GTT_OK;
        err->offset = -1;
        err->message[0] = '\0';
    }
}

gtt_status gtt_error_set(gtt_error *err, gtt_status code, int64_t offset,
                         const char *fmt, ...) {
    if (err != NULL) {
        va_list ap;
        err->code = code;
        err->offset = offset;
        if (fmt != NULL) {
            va_start(ap, fmt);
            vsnprintf(err->message, sizeof(err->message), fmt, ap);
            va_end(ap);
        } else {
            snprintf(err->message, sizeof(err->message), "%s",
                     gtt_status_message(code));
        }
    }
    return code;
}
