/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_OSW_INTERNAL_H
#define GTT_OSW_INTERNAL_H

/*
 * .osw.idx layout (little-endian):
 *   uint32 count
 *   repeat count times:
 *     uint32 offset   (absolute, into the .osw)
 *     uint32 size
 *     uint16 name_len
 *     char   name[name_len]   ("/"-separated, relative)
 */
#define GTT_OSW_IDX_HEADER 4u
#define GTT_OSW_IDX_RECORD 10u
#define GTT_OSW_NAME_MAX 4096u

#endif /* GTT_OSW_INTERNAL_H */
