/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_WINDOW_STREAM_H
#define GTT_WINDOW_STREAM_H

#include <stdint.h>

#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

/*
 * Test-only stream that exposes a byte window [offset, offset+size) of an
 * inner stream. It exists to prove that gtt-core only relies on the
 * gtt_stream contract: the same code path an Android SAF/Shizuku descriptor
 * wrapper would take. Takes ownership of inner.
 */
gtt_status window_stream_new(gtt_stream *inner, int64_t offset, int64_t size,
                             gtt_stream **out, gtt_error *err);

#endif /* GTT_WINDOW_STREAM_H */
