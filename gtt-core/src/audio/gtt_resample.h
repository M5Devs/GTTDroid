/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTT_RESAMPLE_H
#define GTT_RESAMPLE_H

#include <stddef.h>
#include <stdint.h>

/*
 * Streaming band-limited resampler for the audio converter.
 *
 * One output sample costs GTT_RES_TAPS multiply-accumulates; the state is two
 * delay lines of GTT_RES_TAPS samples plus a phase, so a conversion of any
 * length runs in constant memory (a full 53 MB track never becomes PCM in RAM).
 *
 * The kernel is a Kaiser-windowed sinc evaluated from a shared table, with the
 * cutoff lowered when downsampling so content above the target Nyquist folds
 * down instead of aliasing: 44.1 kHz -> 32 kHz keeps 440 Hz at 440 Hz and
 * attenuates what the 32 kHz stream cannot carry.
 */

#define GTT_RES_TAPS 32
#define GTT_RES_MAX_CHANNELS 2

typedef struct gtt_resampler {
    int channels;         /* 1 or 2 */
    int rate_in;
    int rate_out;
    int taps;
    int center;           /* input samples of delay, taps / 2 - 1 */
    double ratio;         /* rate_in / rate_out: input samples per output */
    double phase;         /* position of the next output, in (-1, 0] */
    double cutoff;        /* relative to the input Nyquist, <= 1 */
    uint32_t head;        /* ring index of the newest sample */
    float hist[GTT_RES_MAX_CHANNELS][GTT_RES_TAPS];
} gtt_resampler;

/* Builds the coefficient table once; safe to call repeatedly. Returns 0 when
 * the parameters are unusable (rate <= 0, channels outside 1..2). */
int gtt_resampler_init(gtt_resampler *rs, int rate_in, int rate_out,
                       int channels);

/* Input frames of silence gtt_resampler_flush() pushes to drain the delay. */
int gtt_resampler_tail(const gtt_resampler *rs);

/*
 * Pushes interleaved input samples. out receives up to out_capacity frames per
 * channel (interleaved) and *out_count is the number produced. Callers size
 * out with gtt_resampler_max_output().
 */
void gtt_resampler_push(gtt_resampler *rs, const int16_t *in, size_t frames,
                        int16_t *out, size_t out_capacity, size_t *out_count);

/* Flushes the delay line by pushing gtt_resampler_tail() silent frames. */
void gtt_resampler_flush(gtt_resampler *rs, int16_t *out, size_t out_capacity,
                         size_t *out_count);

/* Worst case output frames for `frames` input frames. */
size_t gtt_resampler_max_output(const gtt_resampler *rs, size_t frames);

#endif /* GTT_RESAMPLE_H */
