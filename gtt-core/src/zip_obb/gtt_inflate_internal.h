/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_INFLATE_INTERNAL_H
#define GTT_INFLATE_INTERNAL_H

#include <stdint.h>

#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

/*
 * Inflates a raw DEFLATE stream (RFC 1951, what ZIP method 8 stores) from `in`
 * to `out`, reading at most in_len bytes from the stream. Both directions are
 * streamed through fixed 64 KiB buffers and a 32 KiB history window, so peak
 * memory is ~160 KiB regardless of the entry or archive size: an AIO APK can
 * hold a 28 MB station and a low-RAM phone must still survive it.
 *
 * On success *out_written receives the inflated length and *out_crc the CRC-32
 * of the inflated bytes. *in_consumed (when non-NULL) receives how many input
 * bytes were used, which can be less than in_len because of final padding.
 */
gtt_status gtt_inflate_stream(gtt_stream *in, uint64_t in_len, gtt_stream *out,
                              uint64_t *out_written, uint32_t *out_crc,
                              uint64_t *in_consumed, gtt_error *err);

#endif /* GTT_INFLATE_INTERNAL_H */
