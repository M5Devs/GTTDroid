/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_MEM_H
#define GTT_MEM_H

#include <stddef.h>
#include <stdint.h>

#include "gtt/gtt_error.h"
#include "gtt/gtt_io.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * In-memory stream, mainly for tests and for embedding small payloads.
 *
 * gtt_mem_stream_new() creates a writable, growable stream starting empty.
 * gtt_mem_stream_from() creates a read-only view over caller-owned bytes; the
 * buffer must outlive the stream. For growable streams, gtt_mem_stream_data()
 * exposes the written bytes (valid until the next write or close).
 */
gtt_status gtt_mem_stream_new(gtt_stream **out, gtt_error *err);
gtt_status gtt_mem_stream_from(const void *data, size_t size, gtt_stream **out,
                               gtt_error *err);

const uint8_t *gtt_mem_stream_data(const gtt_stream *s, size_t *out_size);

#ifdef __cplusplus
}
#endif

#endif /* GTT_MEM_H */
