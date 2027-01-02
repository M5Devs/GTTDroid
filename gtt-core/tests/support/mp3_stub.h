/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_TEST_MP3_STUB_H
#define GTT_TEST_MP3_STUB_H

#include <stddef.h>

/*
 * Fills buf with a run of *consecutive* MPEG-1 Layer III frame headers (44.1
 * kHz, 128 kbit/s, 417 bytes each) and filler bytes. The probe demands a
 * second, matching header after the first frame, so a blob with one header
 * and random bytes is deliberately not audio.
 */
size_t gtt_test_mp3_frames(unsigned char *buf, size_t len, int mono);

/* Same, at an MPEG-1 rate the tests need: 32000, 44100 or 48000. */
size_t gtt_test_mp3_frames_at(unsigned char *buf, size_t len, int rate,
                              int mono);

#endif /* GTT_TEST_MP3_STUB_H */
