/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gtt_test.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#if !defined(_WIN32)
#include <dirent.h>
#endif

static int g_tmp_counter = 0;

const char *test_tmpdir(void) {
    static char path[512];
    const char *base = getenv("TMPDIR");
    if (base == NULL || base[0] == '\0') {
        base = "/tmp";
    }
    snprintf(path, sizeof(path), "%s/gtt-test-%ld-%d", base,
             (long)getpid(), g_tmp_counter++);
    if (mkdir(path, 0777) != 0 && errno != EEXIST) {
        fprintf(stderr, "cannot create %s: %s\n", path, strerror(errno));
        exit(2);
    }
    return path;
}

#if !defined(_WIN32)
static void rm_recursive(const char *path) {
    DIR *dir = opendir(path);
    struct dirent *ent;

    if (dir == NULL) {
        remove(path);
        return;
    }
    while ((ent = readdir(dir)) != NULL) {
        char child[1200];
        struct stat sb;
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
        if (lstat(child, &sb) == 0 && S_ISDIR(sb.st_mode)) {
            rm_recursive(child);
        } else {
            remove(child);
        }
    }
    closedir(dir);
    rmdir(path);
}
#endif

void test_rmrf(const char *path) {
#if defined(_WIN32)
    char cmd[600];
    snprintf(cmd, sizeof(cmd), "rmdir /s /q \"%s\"", path);
    system(cmd);
#else
    rm_recursive(path);
#endif
}

unsigned char *test_read_file(const char *path, size_t *out_size) {
    FILE *f = fopen(path, "rb");
    long size;
    unsigned char *data;

    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    size = ftell(f);
    if (size < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    data = (unsigned char *)malloc((size_t)size + 1);
    if (data == NULL) {
        fclose(f);
        return NULL;
    }
    if (size > 0 && fread(data, 1, (size_t)size, f) != (size_t)size) {
        free(data);
        fclose(f);
        return NULL;
    }
    fclose(f);
    data[size] = '\0';
    if (out_size != NULL) {
        *out_size = (size_t)size;
    }
    return data;
}

int test_write_file(const char *path, const void *data, size_t size) {
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        return -1;
    }
    if (size > 0 && fwrite(data, 1, size, f) != size) {
        fclose(f);
        return -1;
    }
    return fclose(f) == 0 ? 0 : -1;
}

int64_t test_file_size(const char *path) {
    struct stat sb;
    if (stat(path, &sb) != 0) {
        return -1;
    }
    return (int64_t)sb.st_size;
}
