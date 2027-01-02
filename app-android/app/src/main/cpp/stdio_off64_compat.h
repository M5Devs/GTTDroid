/*
 * GTTDroid - app-android JNI bridge
 * Copyright (C) 2026 GTTDroid contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * 32-bit bionic before API 24 has no `fseeko`/`ftello` prototype when
 * `_FILE_OFFSET_BITS=64` is set (only the API 24 `fseeko64` variants), and the
 * API 21 `fseeko` symbol it does export takes a 32-bit offset. gtt-core is
 * compiled here with 64-bit offsets, so it needs a declaration with the 64-bit
 * signature; stdio_off64_compat.c defines it and refuses anything past 2 GB.
 *
 * Force-included into gtt_core for armeabi-v7a at android-21..23 only.
 */
#if defined(__ANDROID__) && __ANDROID_API__ < 24 && !defined(__LP64__) && !defined(__cplusplus)
#ifndef GTT_STDIO_OFF64_COMPAT_H
#define GTT_STDIO_OFF64_COMPAT_H

#include <stdio.h>

int fseeko(FILE *fp, off_t off, int whence);
off_t ftello(FILE *fp);

#endif /* GTT_STDIO_OFF64_COMPAT_H */
#endif
