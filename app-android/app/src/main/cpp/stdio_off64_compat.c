/*
 * GTTDroid - app-android JNI bridge
 * Copyright (C) 2026 GTTDroid contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * `fseeko`/`ftello` with a 64-bit offset for 32-bit Android 5.0-6.0 (API 21-23).
 *
 * stdio on those releases can only address 2 GB, so this shim keeps the wide
 * prototype gtt-core calls and turns anything that does not fit into a loud
 * EOVERFLOW instead of a wrapped, silently wrong seek. See
 * stdio_off64_compat.h and the comment in CMakeLists.txt.
 */

#if defined(__ANDROID__) && __ANDROID_API__ < 24 && !defined(__LP64__)

#include <errno.h>
#include <limits.h>
#include <stdio.h>

int fseeko(FILE *fp, off_t off, int whence) {
    if (off > (off_t)LONG_MAX || off < (off_t)(-1 - (off_t)LONG_MAX - 1)) {
        errno = EOVERFLOW;
        return -1;
    }
    return fseek(fp, (long)off, whence);
}

off_t ftello(FILE *fp) {
    long pos = ftell(fp);
    return (off_t)pos;
}

#endif
