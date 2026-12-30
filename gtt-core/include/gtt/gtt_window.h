/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_WINDOW_H
#define GTT_WINDOW_H

#include <stdint.h>

#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Read-only view of a byte range inside another stream.
 *
 * This is what lets a station archive be read straight out of a 2 GiB
 * main.*.obb without extracting it first: open the OBB once, ask the ZIP
 * parser for the entry's data_offset/size, wrap that range in a window and
 * hand the window to gtt_osw_open_zip().
 *
 * The window does not own base: close the window first, then the base stream.
 * Windows share the base cursor, so a base stream must not be used by two
 * windows (or by the caller) at the same time.
 */
gtt_status gtt_stream_window_open(gtt_stream *base, uint64_t offset,
                                  uint64_t length, gtt_stream **out,
                                  gtt_error *err);

#ifdef __cplusplus
}
#endif

#endif /* GTT_WINDOW_H */
