/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Host file streams and directory helpers. stdio keeps this portable across
 * Linux, macOS, Windows and Android (bionic); large offsets are requested via
 * _FILE_OFFSET_BITS=64 in CMake.
 */

#include "gtt/gtt_file.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#include <sys/stat.h>
#include <sys/types.h>
#define GTT_MKDIR(p) _mkdir(p)
#define GTT_STAT _stat64
#define GTT_STAT_T struct _stat64
#define GTT_FSEEK _fseeki64
#define GTT_FTELL _ftelli64
#define GTT_CHSIZE _chsize_s
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#define GTT_MKDIR(p) mkdir((p), 0777)
#define GTT_STAT stat
#define GTT_STAT_T struct stat
#define GTT_FSEEK fseeko
#define GTT_FTELL ftello
#define GTT_CHSIZE(fd, size) ftruncate((fd), (off_t)(size))
#endif

#include "gtt_internal.h"

typedef struct file_ctx {
    FILE *fp;
} file_ctx;

/* ENOSPC must reach the caller as its own code: the Android UI turns it into
 * "not enough space" instead of a generic I/O failure. */
static gtt_status errno_status(void) {
#if defined(ENOSPC) || defined(EDQUOT)
    if (errno == ENOSPC
#ifdef EDQUOT
        || errno == EDQUOT
#endif
    ) {
        return GTT_ERR_NO_SPACE;
    }
#endif
    return GTT_ERR_IO;
}

static gtt_status file_read(void *ctx, void *buf, size_t len, size_t *out) {
    file_ctx *f = (file_ctx *)ctx;
    size_t got;
    *out = 0;
    if (len == 0) {
        return GTT_OK;
    }
    got = fread(buf, 1, len, f->fp);
    if (got < len && ferror(f->fp)) {
        return GTT_ERR_IO;
    }
    *out = got;
    return GTT_OK;
}

static gtt_status file_write(void *ctx, const void *buf, size_t len,
                             size_t *out) {
    file_ctx *f = (file_ctx *)ctx;
    size_t put;
    *out = 0;
    if (len == 0) {
        return GTT_OK;
    }
    put = fwrite(buf, 1, len, f->fp);
    if (put < len && ferror(f->fp)) {
        return errno_status();
    }
    *out = put;
    return GTT_OK;
}

static gtt_status file_seek(void *ctx, int64_t offset, int whence) {
    file_ctx *f = (file_ctx *)ctx;
    int w = SEEK_SET;
    if (whence == GTT_SEEK_CUR) {
        w = SEEK_CUR;
    } else if (whence == GTT_SEEK_END) {
        w = SEEK_END;
    }
    return GTT_FSEEK(f->fp, (int64_t)offset, w) == 0 ? GTT_OK : GTT_ERR_IO;
}

static gtt_status file_tell(void *ctx, int64_t *out_pos) {
    file_ctx *f = (file_ctx *)ctx;
    int64_t pos = (int64_t)GTT_FTELL(f->fp);
    if (pos < 0) {
        return GTT_ERR_IO;
    }
    *out_pos = pos;
    return GTT_OK;
}

static gtt_status file_size(void *ctx, int64_t *out_size) {
    file_ctx *f = (file_ctx *)ctx;
    int64_t cur;
    int64_t end;

    cur = (int64_t)GTT_FTELL(f->fp);
    if (cur < 0) {
        return GTT_ERR_IO;
    }
    if (GTT_FSEEK(f->fp, 0, SEEK_END) != 0) {
        return GTT_ERR_IO;
    }
    end = (int64_t)GTT_FTELL(f->fp);
    if (GTT_FSEEK(f->fp, cur, SEEK_SET) != 0 || end < 0) {
        return GTT_ERR_IO;
    }
    *out_size = end;
    return GTT_OK;
}

static gtt_status file_set_size(void *ctx, int64_t size) {
    file_ctx *f = (file_ctx *)ctx;
    if (fflush(f->fp) != 0) {
        return errno_status();
    }
#if defined(_WIN32)
    return GTT_CHSIZE(_fileno(f->fp), size) == 0 ? GTT_OK : GTT_ERR_IO;
#else
    return GTT_CHSIZE(fileno(f->fp), size) == 0 ? GTT_OK : errno_status();
#endif
}

static gtt_status file_flush(void *ctx) {
    file_ctx *f = (file_ctx *)ctx;
    return fflush(f->fp) == 0 ? GTT_OK : errno_status();
}

static void file_close(gtt_stream *stream) {
    file_ctx *f = (file_ctx *)stream->ctx;
    if (f != NULL) {
        if (f->fp != NULL) {
            fclose(f->fp);
        }
        free(f);
    }
    free(stream);
}

static const gtt_stream_ops k_file_ops = {
    file_read, file_write, file_seek, file_tell,
    file_size, file_set_size, file_flush, file_close,
};

gtt_status gtt_file_stream_open(const char *path, gtt_open_mode mode,
                                gtt_stream **out, gtt_error *err) {
    static const char *k_modes[] = {"rb", "r+b", "w+b"};
    file_ctx *ctx;
    FILE *fp;

    if (path == NULL || out == NULL || mode < GTT_OPEN_READ ||
        mode > GTT_OPEN_WRITE_TRUNCATE) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid file stream arguments");
    }
    *out = NULL;
    fp = fopen(path, k_modes[mode]);
    if (fp == NULL) {
        gtt_status code = errno == ENOENT ? GTT_ERR_NOT_FOUND : GTT_ERR_IO;
        return gtt_error_set(err, code, -1, "cannot open '%s': %s", path,
                             strerror(errno));
    }
    ctx = (file_ctx *)calloc(1, sizeof(*ctx));
    if (ctx == NULL) {
        fclose(fp);
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                             "cannot allocate file stream");
    }
    ctx->fp = fp;
    *out = (gtt_stream *)calloc(1, sizeof(gtt_stream));
    if (*out == NULL) {
        fclose(fp);
        free(ctx);
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                             "cannot allocate stream handle");
    }
    (*out)->ops = &k_file_ops;
    (*out)->ctx = ctx;
    return GTT_OK;
}

int gtt_file_exists(const char *path) {
    GTT_STAT_T st;
    if (path == NULL) {
        return 0;
    }
    if (GTT_STAT(path, &st) != 0) {
        return 0;
    }
    return (st.st_mode & S_IFMT) == S_IFREG;
}

gtt_status gtt_file_size(const char *path, int64_t *out_size, gtt_error *err) {
    GTT_STAT_T st;
    if (path == NULL || out_size == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid arguments");
    }
    if (GTT_STAT(path, &st) != 0) {
        return gtt_error_set(err, GTT_ERR_NOT_FOUND, -1, "cannot stat '%s'",
                             path);
    }
    *out_size = (int64_t)st.st_size;
    return GTT_OK;
}

gtt_status gtt_mkdir(const char *path, gtt_error *err) {
    GTT_STAT_T st;
    if (path == NULL || path[0] == '\0') {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1, "empty path");
    }
    if (GTT_STAT(path, &st) == 0) {
        return (st.st_mode & S_IFMT) == S_IFDIR
                   ? GTT_OK
                   : gtt_error_set(err, GTT_ERR_EXISTS, -1,
                                   "'%s' exists and is not a directory", path);
    }
    if (GTT_MKDIR(path) != 0 && errno != EEXIST) {
        return gtt_error_set(err, GTT_ERR_IO, -1, "cannot create '%s': %s",
                             path, strerror(errno));
    }
    return GTT_OK;
}

gtt_status gtt_mkdir_parents(const char *path, gtt_error *err) {
    char *copy;
    char *p;
    gtt_status st = GTT_OK;
    size_t len;

    if (path == NULL || path[0] == '\0') {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1, "empty path");
    }
    len = strlen(path);
    copy = (char *)malloc(len + 1);
    if (copy == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    memcpy(copy, path, len + 1);

    for (p = copy + 1; *p != '\0'; p++) {
        if (*p != '/' && *p != '\\') {
            continue;
        }
        *p = '\0';
        st = gtt_mkdir(copy, err);
        *p = '/';
        if (st != GTT_OK) {
            free(copy);
            return st;
        }
    }
    free(copy);
    return st;
}

gtt_status gtt_remove_file(const char *path, gtt_error *err) {
    if (path == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1, "empty path");
    }
    if (remove(path) != 0) {
        return gtt_error_set(err, errno == ENOENT ? GTT_ERR_NOT_FOUND
                                                  : GTT_ERR_IO,
                             -1, "cannot remove '%s': %s", path,
                             strerror(errno));
    }
    return GTT_OK;
}
