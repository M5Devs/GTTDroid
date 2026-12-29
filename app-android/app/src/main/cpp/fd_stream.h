/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTDROID_FD_STREAM_H
#define GTTDROID_FD_STREAM_H

#include <atomic>
#include <cstdint>

#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

/* Receives throttled byte counts from the stream callbacks. */
class ProgressSink {
 public:
  virtual ~ProgressSink() = default;
  virtual void OnProgress(std::int64_t done, std::int64_t total) = 0;
};

/*
 * gtt_stream over a POSIX file descriptor (SAF / ParcelFileDescriptor / plain
 * file). The descriptor is duplicated, so the caller keeps ownership of fd.
 *
 * Every read/write is pread/pwrite at an explicit offset, so no lseek state is
 * shared, and the callbacks abort with GTT_ERR_CANCELLED as soon as *cancel is
 * set. progress may be null.
 */
gtt_stream *FdStreamOpen(int fd, bool writable, std::atomic<bool> *cancel,
                         ProgressSink *progress, gtt_error *err);

/* Expected byte count for progress reporting (0 = derive from the fd size). */
void FdStreamSetProgressTotal(gtt_stream *stream, std::int64_t total);

#endif /* GTTDROID_FD_STREAM_H */
