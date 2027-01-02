/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "fd_stream.h"

#include <errno.h>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

struct FdState {
  int fd = -1;
  bool writable = false;
  std::int64_t size = 0;
  std::int64_t pos = 0;
  std::atomic<bool> *cancel = nullptr;
  ProgressSink *progress = nullptr;
  std::int64_t progress_total = 0;
  std::int64_t reported = 0;
};

FdState *StateOf(void *ctx) { return static_cast<FdState *>(ctx); }

void Report(FdState *state, std::int64_t done, std::int64_t total) {
  if (state->progress == nullptr) {
    return;
  }
  if (state->progress_total > 0) {
    total = state->progress_total;
    if (done > total) {
      done = total;
    }
  }
  const std::int64_t step = total > 0 ? total / 100 : (1 << 20);
  if (done == total || done - state->reported >= (step > 0 ? step : 1)) {
    state->reported = done;
    state->progress->OnProgress(done, total);
  }
}

gtt_status FdRead(void *ctx, void *buf, size_t len, size_t *out) {
  FdState *state = StateOf(ctx);
  *out = 0;
  if (state->cancel != nullptr && state->cancel->load()) {
    return GTT_ERR_CANCELLED;
  }
  if (len == 0) {
    return GTT_OK;
  }
  const std::int64_t remaining = state->size - state->pos;
  if (remaining <= 0) {
    return GTT_OK;
  }
  size_t want = len;
  if (static_cast<std::int64_t>(want) > remaining) {
    want = static_cast<size_t>(remaining);
  }
  ssize_t got = pread(state->fd, buf, want, static_cast<off_t>(state->pos));
  if (got < 0) {
    return errno == EINTR ? GTT_OK : GTT_ERR_IO;
  }
  state->pos += got;
  *out = static_cast<size_t>(got);
  Report(state, state->pos, state->size);
  return GTT_OK;
}

namespace {

/* ENOSPC gets its own status so the UI can say "need X, have Y". */
gtt_status ErrnoStatus() {
  if (errno == ENOSPC || errno == EDQUOT) {
    return GTT_ERR_NO_SPACE;
  }
  return GTT_ERR_IO;
}

}  // namespace

gtt_status FdWrite(void *ctx, const void *buf, size_t len, size_t *out) {
  FdState *state = StateOf(ctx);
  *out = 0;
  if (!state->writable) {
    return GTT_ERR_UNSUPPORTED;
  }
  if (state->cancel != nullptr && state->cancel->load()) {
    return GTT_ERR_CANCELLED;
  }
  if (len == 0) {
    return GTT_OK;
  }
  ssize_t put = pwrite(state->fd, buf, len, static_cast<off_t>(state->pos));
  if (put < 0) {
    return errno == EINTR ? GTT_OK : ErrnoStatus();
  }
  state->pos += put;
  if (state->pos > state->size) {
    state->size = state->pos;
  }
  *out = static_cast<size_t>(put);
  Report(state, state->pos, state->size);
  return GTT_OK;
}

gtt_status FdSeek(void *ctx, std::int64_t offset, int whence) {
  FdState *state = StateOf(ctx);
  std::int64_t base = 0;
  if (whence == GTT_SEEK_CUR) {
    base = state->pos;
  } else if (whence == GTT_SEEK_END) {
    base = state->size;
  }
  const std::int64_t target = base + offset;
  if (target < 0) {
    return GTT_ERR_RANGE;
  }
  state->pos = target;
  return GTT_OK;
}

gtt_status FdTell(void *ctx, std::int64_t *out) {
  *out = StateOf(ctx)->pos;
  return GTT_OK;
}

gtt_status FdSize(void *ctx, std::int64_t *out) {
  FdState *state = StateOf(ctx);
  struct stat st;
  if (fstat(state->fd, &st) != 0) {
    return GTT_ERR_IO;
  }
  state->size = static_cast<std::int64_t>(st.st_size);
  *out = state->size;
  return GTT_OK;
}

gtt_status FdSetSize(void *ctx, std::int64_t size) {
  FdState *state = StateOf(ctx);
  if (!state->writable || size < 0) {
    return GTT_ERR_UNSUPPORTED;
  }
  if (ftruncate(state->fd, static_cast<off_t>(size)) != 0) {
    return ErrnoStatus();
  }
  state->size = size;
  if (state->pos > size) {
    state->pos = size;
  }
  return GTT_OK;
}

gtt_status FdFlush(void *ctx) {
  FdState *state = StateOf(ctx);
  if (!state->writable) {
    return GTT_OK;
  }
  /* fsync on a content-provider fd may be unsupported; that is not fatal. */
  if (fsync(state->fd) != 0 && errno != EINVAL && errno != EROFS) {
    return GTT_ERR_IO;
  }
  return GTT_OK;
}

void FdClose(gtt_stream *stream) {
  FdState *state = StateOf(stream->ctx);
  if (state != nullptr) {
    if (state->fd >= 0) {
      close(state->fd);
    }
    delete state;
  }
  free(stream);
}

const gtt_stream_ops kFdOps = {FdRead,  FdWrite, FdSeek,  FdTell,
                               FdSize, FdSetSize, FdFlush, FdClose};

}  // namespace

void FdStreamSetProgressTotal(gtt_stream *stream, std::int64_t total) {
  if (stream == nullptr || stream->ctx == nullptr) {
    return;
  }
  StateOf(stream->ctx)->progress_total = total > 0 ? total : 0;
}

gtt_stream *FdStreamOpen(int fd, bool writable, std::atomic<bool> *cancel,
                         ProgressSink *progress, gtt_error *err) {
  if (fd < 0) {
    gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1, "invalid file descriptor");
    return nullptr;
  }
  /* Duplicate so the caller keeps ownership of its descriptor. */
  const int owned = dup(fd);
  if (owned < 0) {
    gtt_error_set(err, GTT_ERR_IO, -1, "cannot duplicate the file descriptor");
    return nullptr;
  }
  FdState *state = new (std::nothrow) FdState();
  if (state == nullptr) {
    gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    close(owned);
    return nullptr;
  }
  state->fd = owned;
  state->writable = writable;
  state->cancel = cancel;
  state->progress = progress;

  struct stat st;
  if (fstat(owned, &st) != 0) {
    gtt_error_set(err, GTT_ERR_IO, -1, "cannot stat the file descriptor");
    close(owned);
    delete state;
    return nullptr;
  }
  state->size = static_cast<std::int64_t>(st.st_size);

  gtt_stream *stream = static_cast<gtt_stream *>(calloc(1, sizeof(gtt_stream)));
  if (stream == nullptr) {
    gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    close(owned);
    delete state;
    return nullptr;
  }
  stream->ops = &kFdOps;
  stream->ctx = state;
  return stream;
}
