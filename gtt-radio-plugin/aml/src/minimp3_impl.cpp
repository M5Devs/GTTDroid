/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Single translation unit that instantiates the minimp3 decoder
 * (third_party/minimp3/minimp3.h, CC0). Every other file only sees the
 * declarations, so the decoder exists exactly once in libgttradio.so.
 */

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"
