/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_ERROR_H
#define GTT_ERROR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Every public function returns a gtt_status. GTT_OK is zero; every failure is
 * a distinct, stable numeric code so callers (including JNI bridges) can map
 * them to their own error types without string matching.
 */
typedef enum gtt_status {
    GTT_OK = 0,
    GTT_ERR_INVALID_ARGUMENT = 1, /* NULL handle, empty name, bad option       */
    GTT_ERR_IO = 2,               /* host stream reported a failure            */
    GTT_ERR_OUT_OF_MEMORY = 3,
    GTT_ERR_NOT_FOUND = 4,        /* entry / file does not exist               */
    GTT_ERR_EXISTS = 5,           /* destination exists and overwrite is off   */
    GTT_ERR_FORMAT = 6,           /* structurally invalid container            */
    GTT_ERR_TRUNCATED = 7,        /* container ends before the declared data   */
    GTT_ERR_UNSUPPORTED = 8,      /* valid but unsupported feature             */
    GTT_ERR_ENCRYPTED = 9,        /* entry is encrypted                        */
    GTT_ERR_ZIP64 = 10,           /* ZIP64 structures are not supported        */
    GTT_ERR_COMPRESSED = 11,      /* in-place patch needs a STORE entry        */
    GTT_ERR_MULTI_DISK = 12,      /* spanned / multi-disk archive              */
    GTT_ERR_TOO_LARGE = 13,       /* value does not fit the on-disk field      */
    GTT_ERR_RANGE = 14,           /* offset/size outside the container         */
    GTT_ERR_CRC = 15,             /* checksum mismatch                         */
    GTT_ERR_BUFFER_TOO_SMALL = 16, /* reserved: caller buffer too small       */
    GTT_ERR_NAME = 17,            /* unsafe or malformed entry name            */
    GTT_ERR_CANCELLED = 18,       /* reserved: visitor callback asked to stop  */
    GTT_ERR_NO_SPACE = 19         /* destination ran out of space (ENOSPC)     */
} gtt_status;

#define GTT_ERROR_MESSAGE_MAX 256

typedef struct gtt_error {
    gtt_status code;
    int64_t offset; /* stream offset related to the failure, or -1 */
    char message[GTT_ERROR_MESSAGE_MAX];
} gtt_error;

/* Short stable identifier, e.g. "GTT_ERR_COMPRESSED". */
const char *gtt_status_name(gtt_status status);

/* One-line human readable explanation. */
const char *gtt_status_message(gtt_status status);

void gtt_error_clear(gtt_error *err);

/*
 * Records a failure in *err (when err is not NULL) and returns code, so the
 * usual pattern is `return gtt_error_set(err, GTT_ERR_IO, pos, "...");`.
 */
gtt_status gtt_error_set(gtt_error *err, gtt_status code, int64_t offset,
                         const char *fmt, ...);

#ifdef __cplusplus
}
#endif

#endif /* GTT_ERROR_H */
