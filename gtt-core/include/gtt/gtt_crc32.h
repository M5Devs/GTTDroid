/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_CRC32_H
#define GTT_CRC32_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* CRC-32 (IEEE 802.3, reflected, poly 0xEDB88320), the ZIP checksum. */
#define GTT_CRC32_INIT 0u

/*
 * zlib-style chaining: gtt_crc32(0, NULL, 0) == 0 and
 * crc = gtt_crc32(crc, chunk, n) can be fed incrementally.
 */
uint32_t gtt_crc32(uint32_t seed, const void *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* GTT_CRC32_H */
