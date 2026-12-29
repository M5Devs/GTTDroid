/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_PLAYBACK_H
#define GTTRADIO_PLAYBACK_H

#include <string_view>

namespace gttradio {

/* The three classic GTA: San Andreas PC radio modes. */
enum class PlaybackMode {
  kRandom = 0,     /* reshuffled every cycle */
  kSequential = 1, /* file order, loops */
  kRadio = 2,      /* continuous station: joins mid-playlist, then loops */
};

const char* PlaybackModeName(PlaybackMode mode);
bool PlaybackModeFromString(std::string_view text, PlaybackMode* out);

}  // namespace gttradio

#endif /* GTTRADIO_PLAYBACK_H */
