/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_GTT_H
#define GTT_GTT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GTT_VERSION_MAJOR 0
#define GTT_VERSION_MINOR 1
#define GTT_VERSION_PATCH 0
#define GTT_VERSION_STRING "0.1.0"

/* Default buffer size used by every streaming loop in gtt-core. */
#define GTT_DEFAULT_BUFFER_SIZE (64u * 1024u)

typedef enum gtt_log_level {
    GTT_LOG_DEBUG = 0,
    GTT_LOG_INFO = 1,
    GTT_LOG_WARNING = 2,
    GTT_LOG_ERROR = 3
} gtt_log_level;

/* Optional callback used to report non-fatal findings (e.g. "MP3 is stereo"). */
typedef void (*gtt_log_fn)(void *user, gtt_log_level level, const char *message);

const char *gtt_version_string(void);

#ifdef __cplusplus
}
#endif

#endif /* GTT_GTT_H */
