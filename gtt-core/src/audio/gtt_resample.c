/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gtt_resample.h"

#include <math.h>
#include <string.h>

/*
 * The kernel table holds sin(pi x) / (pi x) and the Kaiser window separately,
 * both sampled over |u| <= GTT_RES_TAPS / 2 and read with linear interpolation.
 * Keeping them apart lets the cutoff follow the rate ratio without rebuilding
 * the table: a 44.1 kHz -> 32 kHz conversion needs 0.7257 of the input Nyquist.
 */
#define GTT_RES_TABLE 4096
#define GTT_RES_HALF ((double)GTT_RES_TAPS / 2.0)
#define GTT_RES_KAISER_BETA 8.0

static float s_sinc[GTT_RES_TABLE + 2];
static float s_window[GTT_RES_TABLE + 2];
static int s_table_ready;

static double bessel_i0(double x) {
    double sum = 1.0;
    double term = 1.0;
    double y = x * x / 4.0;
    int k;
    for (k = 1; k < 32; k++) {
        term *= y / ((double)k * (double)k);
        sum += term;
        if (term < sum * 1e-12) {
            break;
        }
    }
    return sum;
}

static void build_table(void) {
    const double norm = 1.0 / bessel_i0(GTT_RES_KAISER_BETA);
    int i;
    for (i = 0; i <= GTT_RES_TABLE + 1; i++) {
        double x = GTT_RES_HALF * (double)i / (double)GTT_RES_TABLE;
        double r = GTT_RES_HALF > 0.0 ? x / GTT_RES_HALF : 1.0;
        double w = 0.0;
        s_sinc[i] = x == 0.0 ? 1.0f : (float)(sin(M_PI * x) / (M_PI * x));
        if (r < 1.0) {
            w = bessel_i0(GTT_RES_KAISER_BETA * sqrt(1.0 - r * r)) * norm;
        }
        s_window[i] = (float)w;
    }
    s_table_ready = 1;
}

/* Linear lookup of a table sampled on [0, GTT_RES_HALF]. */
static double look(const float *table, double x) {
    double t;
    size_t i;
    double frac;
    if (x <= 0.0) {
        return table[0];
    }
    if (x >= GTT_RES_HALF) {
        return 0.0;
    }
    t = x * (double)GTT_RES_TABLE / GTT_RES_HALF;
    i = (size_t)t;
    frac = t - (double)i;
    if (i >= GTT_RES_TABLE) {
        return table[GTT_RES_TABLE];
    }
    return (double)table[i] * (1.0 - frac) + (double)table[i + 1] * frac;
}

int gtt_resampler_init(gtt_resampler *rs, int rate_in, int rate_out,
                       int channels) {
    if (rs == NULL || rate_in <= 0 || rate_out <= 0 || channels < 1 ||
        channels > GTT_RES_MAX_CHANNELS) {
        return 0;
    }
    if (!s_table_ready) {
        build_table();
    }
    memset(rs, 0, sizeof(*rs));
    rs->channels = channels;
    rs->rate_in = rate_in;
    rs->rate_out = rate_out;
    rs->taps = GTT_RES_TAPS;
    rs->center = GTT_RES_TAPS / 2;
    rs->ratio = (double)rate_in / (double)rate_out;
    rs->phase = 0.0;
    /* Downsampling lowers the cutoff so nothing above the output Nyquist
     * survives; upsampling keeps the full input band. */
    rs->cutoff = rate_out >= rate_in ? 1.0 : (double)rate_out / (double)rate_in;
    return 1;
}

int gtt_resampler_tail(const gtt_resampler *rs) {
    return rs == NULL ? 0 : rs->taps;
}

size_t gtt_resampler_max_output(const gtt_resampler *rs, size_t frames) {
    double n;
    if (rs == NULL) {
        return 0;
    }
    n = (double)frames / rs->ratio;
    return (size_t)n + 4;
}

/* Emits every output whose position has been reached, consuming `phase`. */
static void drain(gtt_resampler *rs, int16_t *out, size_t out_capacity,
                  size_t *out_count) {
    size_t count = *out_count;
    const int taps = rs->taps;
    while (rs->phase <= 0.0 && count < out_capacity) {
        int c;
        for (c = 0; c < rs->channels; c++) {
            double acc = 0.0;
            double sum = 0.0;
            int k;
            for (k = 0; k < taps; k++) {
                /* hist[(head - k) & mask] holds x[n - k]; the output sits
                 * `center` samples behind n, so u = k - center + phase is the
                 * distance from the output time to that sample. */
                const uint32_t idx = (rs->head - (uint32_t)k) &
                                     (uint32_t)(GTT_RES_TAPS - 1);
                const double u = (double)(k - rs->center) + rs->phase;
                const double a = u < 0.0 ? -u : u;
                double w;
                if (a >= GTT_RES_HALF) {
                    continue;
                }
                w = rs->cutoff * look(s_sinc, rs->cutoff * a) *
                    look(s_window, a);
                acc += (double)rs->hist[c][idx] * w;
                sum += w;
            }
            /* Normalising per phase removes the gain ripple of the table and
             * keeps DC at exactly 1.0. */
            if (sum > 1e-9) {
                acc /= sum;
            }
            if (acc > 32767.0) {
                acc = 32767.0;
            } else if (acc < -32768.0) {
                acc = -32768.0;
            }
            out[count * rs->channels + c] = (int16_t)(acc < 0.0 ? acc - 0.5
                                                               : acc + 0.5);
        }
        count++;
        rs->phase += rs->ratio;
    }
    *out_count = count;
}

void gtt_resampler_push(gtt_resampler *rs, const int16_t *in, size_t frames,
                        int16_t *out, size_t out_capacity, size_t *out_count) {
    size_t i;
    *out_count = 0;
    if (rs == NULL || in == NULL) {
        return;
    }
    for (i = 0; i < frames; i++) {
        int c;
        rs->head = (rs->head + 1u) & (uint32_t)(GTT_RES_TAPS - 1);
        for (c = 0; c < rs->channels; c++) {
            rs->hist[c][rs->head] = (float)in[i * rs->channels + c];
        }
        /* Emit before advancing: at push n the next output sits at
         * n + phase, and phase <= 0 means that time has been reached. */
        drain(rs, out, out_capacity, out_count);
        rs->phase -= 1.0;
    }
}

void gtt_resampler_flush(gtt_resampler *rs, int16_t *out, size_t out_capacity,
                         size_t *out_count) {
    static const int16_t silence[GTT_RES_MAX_CHANNELS] = {0, 0};
    int i;
    size_t produced = 0;
    *out_count = 0;
    if (rs == NULL) {
        return;
    }
    for (i = 0; i < rs->taps; i++) {
        size_t n = 0;
        gtt_resampler_push(rs, silence, 1, out + produced * rs->channels,
                           out_capacity - produced, &n);
        produced += n;
        if (produced >= out_capacity) {
            break;
        }
    }
    *out_count = produced;
}
