/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Slot-matched conversion, proved end to end.
 *
 * The bug this guards against: a 44.1 kHz stereo track installed into a 32 kHz
 * mono slot played slow and pitched down on a real phone. Every test here
 * encodes a real MP3 tone with the vendored encoder, converts it, decodes the
 * result again and measures what the game would hear: one channel, 32 kHz, the
 * same duration and the same pitch.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__linux__)
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "gtt/gtt_audio.h"
#include "gtt/gtt_convert.h"
#include "gtt/gtt_file.h"
#include "gtt/gtt_osw.h"
#include "gtt_test.h"
#include "support/mp3_stub.h"
#include "minimp3.h"
#include "shine.h"

#define TONE_HZ 440.0

/* dir/name into out; empty when it would not fit. */
static void join_path(char *out, size_t len, const char *dir,
                      const char *name) {
    size_t d = strlen(dir);
    size_t n = strlen(name);
    if (d + n + 2 > len) {
        out[0] = '\0';
        return;
    }
    memcpy(out, dir, d);
    out[d] = '/';
    memcpy(out + d + 1, name, n);
    out[d + 1 + n] = '\0';
}

/* Creates dir (gtt_mkdir_parents works on a file path). */
static void make_dir(const char *dir) {
    char probe[1024];
    gtt_error err;
    gtt_error_clear(&err);
    join_path(probe, sizeof(probe), dir, "probe");
    gtt_mkdir_parents(probe, &err);
}

/* Encodes `seconds` of a sine into a real CBR MP3 at rate/ch. */
static int make_tone_mp3(const char *path, int rate, int channels,
                         double seconds, int kbps) {
    shine_config_t cfg;
    shine_t enc;
    FILE *f;
    int pass;
    long long total = (long long)(seconds * rate);
    long long at = 0;
    int16_t *pcm;
    int ok = 1;

    shine_set_config_mpeg_defaults(&cfg.mpeg);
    cfg.wave.channels = channels;
    cfg.wave.samplerate = rate;
    cfg.mpeg.mode = channels == 1 ? SHINE_MONO : SHINE_JOINT_STEREO;
    cfg.mpeg.bitrate = kbps;
    cfg.mpeg.quality = 1;
    enc = shine_initialise(&cfg);
    if (enc == NULL) {
        return 0;
    }
    pass = shine_samples_per_pass(enc);
    pcm = (int16_t *)malloc(sizeof(int16_t) * (size_t)pass * (size_t)channels);
    f = fopen(path, "wb");
    if (pcm == NULL || f == NULL) {
        free(pcm);
        if (f != NULL) {
            fclose(f);
        }
        shine_close(enc);
        return 0;
    }
    while (at < total) {
        int i;
        int written = 0;
        unsigned char *data;
        for (i = 0; i < pass; i++) {
            double t = (double)(at + i) / (double)rate;
            int16_t v = (int16_t)(9000.0 * sin(2.0 * M_PI * TONE_HZ * t));
            if (channels == 2) {
                pcm[i * 2] = v;
                pcm[i * 2 + 1] = v;
            } else {
                pcm[i] = v;
            }
        }
        at += pass;
        data = shine_encode_buffer_interleaved(enc, pcm, &written);
        if (written > 0 && fwrite(data, 1, (size_t)written, f) != (size_t)written) {
            ok = 0;
            break;
        }
        if (written < 0) {
            ok = 0;
            break;
        }
    }
    if (ok) {
        int written = 0;
        unsigned char *data = shine_flush(enc, &written);
        if (written > 0 && fwrite(data, 1, (size_t)written, f) != (size_t)written) {
            ok = 0;
        }
    }
    fclose(f);
    free(pcm);
    shine_close(enc);
    return ok;
}

typedef struct decoded {
    int channels;
    int rate;
    long long samples; /* per channel */
    double amplitude_at; /* Goertzel magnitude at `at_hz` over 0.5 s */
    double crossings_hz; /* frequency from zero crossings over the same window */
} decoded;

/* Decodes an MP3 payload and measures it at `at_hz`. */
static int measure_mp3(const char *path, double at_hz, decoded *out) {
    FILE *f = fopen(path, "rb");
    mp3dec_t dec;
    mp3dec_frame_info_t info;
    unsigned char *buf;
    long size;
    long at = 0;
    int16_t *pcm;
    long long total = 0;
    double *mono = NULL;
    long long mono_n = 0;
    long long mono_cap = 0;

    memset(out, 0, sizeof(*out));
    if (f == NULL) {
        return 0;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0) {
        fclose(f);
        return 0;
    }
    buf = (unsigned char *)malloc((size_t)size + 16);
    pcm = (int16_t *)malloc(sizeof(int16_t) * MINIMP3_MAX_SAMPLES_PER_FRAME);
    if (buf == NULL || pcm == NULL || fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        free(pcm);
        free(mono);
        fclose(f);
        return 0;
    }
    fclose(f);
    mp3dec_init(&dec);
    while (at < size) {
        int samples = mp3dec_decode_frame(&dec, buf + at, (int)(size - at), pcm,
                                          &info);
        if (info.frame_bytes <= 0) {
            break;
        }
        at += info.frame_bytes;
        if (samples <= 0) {
            continue;
        }
        if (out->rate == 0) {
            out->rate = info.hz;
            out->channels = info.channels;
        }
        total += samples;
        if (mono_n + samples > mono_cap) {
            long long cap = mono_cap ? mono_cap * 2 : 65536;
            double *grown;
            while (cap < mono_n + samples) {
                cap *= 2;
            }
            grown = (double *)realloc(mono, sizeof(double) * (size_t)cap);
            if (grown == NULL) {
                free(buf);
                free(pcm);
                free(mono);
                return 0;
            }
            mono = grown;
            mono_cap = cap;
        }
        {
            int i;
            for (i = 0; i < samples; i++) {
                mono[mono_n++] = info.channels == 2
                                     ? 0.5 * ((double)pcm[i * 2] + pcm[i * 2 + 1])
                                     : (double)pcm[i];
            }
        }
    }
    free(buf);
    free(pcm);
    if (total == 0) {
        free(mono);
        return 0;
    }
    out->samples = total;
    out->rate = out->rate > 0 ? out->rate : 32000;
    /* Analyse the middle 0.5 s, away from the encoder delay. */
    {
        long long window = out->rate / 2;
        long long start = total / 2 - window / 2;
        double coeff;
        double w;
        double s0 = 0.0, s1 = 0.0, s2 = 0.0;
        long long i;
        long crossings = 0;
        double *seg;
        if (start < 0) {
            start = 0;
        }
        if (start + window > total) {
            window = total - start;
        }
        seg = (double *)malloc(sizeof(double) * (size_t)window);
        if (seg == NULL) {
            free(mono);
            return 0;
        }
        memcpy(seg, mono + start, sizeof(double) * (size_t)window);
        free(mono);
        w = 2.0 * M_PI * at_hz / (double)out->rate;
        coeff = 2.0 * cos(w);
        for (i = 0; i < window; i++) {
            s0 = seg[i] + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        out->amplitude_at =
            sqrt(s1 * s1 + s2 * s2 - coeff * s1 * s2) * 2.0 / (double)window;
        for (i = 1; i < window; i++) {
            if ((seg[i - 1] < 0.0) != (seg[i] < 0.0)) {
                crossings++;
            }
        }
        out->crossings_hz =
            (double)crossings / 2.0 / ((double)window / (double)out->rate);
        free(seg);
    }
    return 1;
}

static void convert_file(const char *in_path, const char *out_path,
                         int rate, int channels, gtt_convert_report *report,
                         gtt_status *status) {
    gtt_stream *in = NULL;
    gtt_stream *out = NULL;
    gtt_error err;
    gtt_convert_options opts;
    int64_t size = 0;

    gtt_error_clear(&err);
    memset(report, 0, sizeof(*report));
    gtt_convert_options_init(&opts);
    opts.target_sample_rate = rate;
    opts.target_channels = channels;
    *status = gtt_file_stream_open(in_path, GTT_OPEN_READ, &in, &err);
    if (*status != GTT_OK) {
        return;
    }
    *status = gtt_file_stream_open(out_path, GTT_OPEN_WRITE_TRUNCATE, &out, &err);
    if (*status != GTT_OK) {
        gtt_stream_close(in);
        return;
    }
    gtt_stream_size(in, &size);
    *status = gtt_convert_stream(in, 0, (uint64_t)size, out, &opts, report, NULL,
                                 NULL, &err);
    gtt_stream_close(out);
    gtt_stream_close(in);
}

static void check_converted(const char *label, int src_rate, int src_channels,
                            int target_rate, int target_channels) {
    char in_path[1024];
    char out_path[1024];
    gtt_convert_report report;
    gtt_status status;
    decoded out;
    gtt_audio_info info;
    gtt_stream *stream = NULL;
    gtt_error err;
    int64_t out_size = 0;
    double source_seconds = 20.0;

    {
        char name[64];
        snprintf(name, sizeof(name), "%s-in.mp3", label);
        join_path(in_path, sizeof(in_path), test_tmpdir(), name);
        snprintf(name, sizeof(name), "%s-out.mp3", label);
        join_path(out_path, sizeof(out_path), test_tmpdir(), name);
    }
    CHECK(make_tone_mp3(in_path, src_rate, src_channels, source_seconds,
                        src_channels == 2 ? 128 : 96));

    convert_file(in_path, out_path, target_rate, target_channels, &report,
                 &status);
    CHECK_MSG(status == GTT_OK, "%s: convert failed (%d)", label, (int)status);
    CHECK_MSG(report.converted == 1, "%s: expected a conversion", label);
    CHECK_EQ_U64(report.target_rate, (unsigned)target_rate);
    CHECK_EQ_U64(report.target_channels, (unsigned)target_channels);
    CHECK_MSG(report.output_bytes > 0, "%s: no output", label);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(out_path, GTT_OPEN_READ, &stream, &err) == GTT_OK);
    if (stream != NULL) {
        gtt_stream_size(stream, &out_size);
        CHECK_EQ_U64(out_size, report.output_bytes);
        {
            gtt_audio_info head;
            CHECK(gtt_audio_scan_stream(stream, 0, (uint64_t)out_size, &head,
                                        &err) == GTT_OK);
            /* Nothing but MPEG frames: no ID3, no Xing. */
            CHECK_MSG(head.has_id3 == 0, "%s: output carries an ID3 tag", label);
            CHECK_MSG(head.is_vbr == 0, "%s: output carries a Xing header", label);
            CHECK_MSG(head.layer == 3, "%s: output is not Layer III", label);
        }
        gtt_stream_close(stream);
    }

    memset(&info, 0, sizeof(info));
    CHECK_MSG(measure_mp3(out_path, TONE_HZ, &out), "%s: cannot decode output",
              label);
    CHECK_MSG(out.channels == target_channels, "%s: %d channels, wanted %d",
              label, out.channels, target_channels);
    CHECK_MSG(out.rate == target_rate, "%s: %d Hz, wanted %d", label, out.rate,
              target_rate);

    /* Duration within 1%: the whole point of a correct resample is that the
     * track is not stretched. */
    {
        double seconds = (double)out.samples / (double)out.rate;
        double expected = (double)report.samples / (double)src_rate;
        /* The encoder pads the tail with silence (its flush frame plus the
         * decoder delay); what must not happen is stretching, which a wrong
         * rate shows as +38% and a wrong channel count as +100%. */
        double tolerance = 0.15 + 0.01 * expected;
        CHECK_MSG(fabs(seconds - expected) < tolerance,
                  "%s: %.3f s of output for %.3f s of audio", label, seconds,
                  expected);
        CHECK_MSG(fabs(seconds - source_seconds) < 0.15 + 0.01 * source_seconds,
                  "%s: %.3f s of output for a %.1f s track", label, seconds,
                  source_seconds);
    }
    /* Pitch: 440 Hz in, 440 Hz out, at full level. A wrong rate shows up as
     * 440 * 32000/44100 = 319 Hz, which this rejects. */
    CHECK_MSG(fabs(out.crossings_hz - TONE_HZ) < 5.0,
              "%s: measured %.1f Hz from zero crossings", label,
              out.crossings_hz);
    CHECK_MSG(out.amplitude_at > 9000.0 * 0.6,
              "%s: 440 Hz amplitude dropped to %.0f", label, out.amplitude_at);
}

static void test_44100_stereo_to_32k_mono(void) {
    check_converted("441-st", 44100, 2, 32000, 1);
}

static void test_48000_stereo_to_32k_mono(void) {
    check_converted("48-st", 48000, 2, 32000, 1);
}

static void test_44100_stereo_to_22050_mono(void) {
    check_converted("441-22", 44100, 2, 22050, 1);
}

static void test_mono_44k_to_stereo_32k(void) {
    check_converted("mono-up", 44100, 1, 32000, 2);
}

static void test_fast_path_copies_untouched(void) {
    char in_path[1024];
    char out_path[1024];
    gtt_convert_report report;
    gtt_status status;
    unsigned char *a = NULL;
    unsigned char *b = NULL;
    size_t a_size = 0;
    size_t b_size = 0;

    join_path(in_path, sizeof(in_path), test_tmpdir(), "fast-in.mp3");
    join_path(out_path, sizeof(out_path), test_tmpdir(), "fast-out.mp3");
    CHECK(make_tone_mp3(in_path, 32000, 1, 2.0, 96));
    convert_file(in_path, out_path, 32000, 1, &report, &status);
    CHECK(status == GTT_OK);
    CHECK_MSG(report.converted == 0, "a matching track must not be re-encoded");
    a = test_read_file(in_path, &a_size);
    b = test_read_file(out_path, &b_size);
    CHECK(a != NULL && b != NULL);
    CHECK_EQ_U64(a_size, b_size);
    CHECK(a_size == b_size && memcmp(a, b, a_size) == 0);
    free(a);
    free(b);
}

static void test_fallback_target_is_32k_mono(void) {
    gtt_audio_info info;
    gtt_convert_options opts;

    memset(&info, 0, sizeof(info));
    info.kind = GTT_AUDIO_MP3;
    info.has_frame = 1;
    info.sample_rate = 44100;
    info.channels = 2;
    info.bitrate_kbps = 128;
    gtt_convert_options_init(&opts);
    CHECK_EQ_U64(opts.target_sample_rate, 0);
    CHECK(gtt_convert_is_passthrough(&info, &opts) == 0);

    /* 0 means "the fallback": mono 32 kHz. */
    CHECK_EQ_U64(GTT_CONVERT_FALLBACK_RATE, 32000);
    CHECK_EQ_U64(GTT_CONVERT_FALLBACK_CHANNELS, 1);
    {
        gtt_audio_info mono32k = info;
        mono32k.sample_rate = 32000;
        mono32k.channels = 1;
        CHECK(gtt_convert_is_passthrough(&mono32k, &opts) == 1);
    }
}

static void test_estimate_is_close_to_the_result(void) {
    char in_path[1024];
    char out_path[1024];
    gtt_convert_report report;
    gtt_status status;
    gtt_audio_info info;
    gtt_convert_options opts;
    gtt_stream *stream = NULL;
    gtt_error err;
    int64_t size = 0;
    uint64_t estimate;

    join_path(in_path, sizeof(in_path), test_tmpdir(), "est-in.mp3");
    join_path(out_path, sizeof(out_path), test_tmpdir(), "est-out.mp3");
    CHECK(make_tone_mp3(in_path, 44100, 2, 5.0, 128));
    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(in_path, GTT_OPEN_READ, &stream, &err) == GTT_OK);
    gtt_stream_size(stream, &size);
    memset(&info, 0, sizeof(info));
    CHECK(gtt_audio_scan_stream(stream, 0, (uint64_t)size, &info, &err) == GTT_OK);
    gtt_stream_close(stream);
    gtt_convert_options_init(&opts);
    estimate = gtt_convert_estimate_bytes(&info, (uint64_t)size, &opts);

    convert_file(in_path, out_path, 0, 0, &report, &status);
    CHECK(status == GTT_OK);
    CHECK_MSG(report.output_bytes <= estimate,
              "the estimate (%llu) must not be below the result (%llu)",
              (unsigned long long)estimate,
              (unsigned long long)report.output_bytes);
    CHECK_MSG(report.output_bytes * 10 >= estimate * 9,
              "the estimate (%llu) is far above the result (%llu)",
              (unsigned long long)estimate,
              (unsigned long long)report.output_bytes);
}

/* Converts a file and returns the status, keeping the error message. */
static gtt_status convert_expecting_failure(const char *in_path,
                                            gtt_error *err) {
    char out_path[1024];
    gtt_stream *in = NULL;
    gtt_stream *out = NULL;
    gtt_convert_report report;
    gtt_convert_options opts;
    int64_t size = 0;
    gtt_status st;

    join_path(out_path, sizeof(out_path), test_tmpdir(), "refused-out.mp3");
    gtt_error_clear(err);
    gtt_convert_options_init(&opts);
    opts.target_sample_rate = 32000;
    opts.target_channels = 1;
    if (gtt_file_stream_open(in_path, GTT_OPEN_READ, &in, err) != GTT_OK) {
        return GTT_ERR_IO;
    }
    if (gtt_file_stream_open(out_path, GTT_OPEN_WRITE_TRUNCATE, &out, err) !=
        GTT_OK) {
        gtt_stream_close(in);
        return GTT_ERR_IO;
    }
    gtt_stream_size(in, &size);
    st = gtt_convert_stream(in, 0, (uint64_t)size, out, &opts, &report, NULL,
                            NULL, err);
    gtt_stream_close(out);
    gtt_stream_close(in);
    return st;
}

static void test_errors(void) {
    char in_path[1024];
    char out_path[1024];
    gtt_status status;
    gtt_stream *in = NULL;
    gtt_stream *out = NULL;
    gtt_error err;
    gtt_convert_options opts;
    gtt_audio_info info;
    int64_t size = 0;
    static const unsigned char junk[8192] = {0x11, 0x22, 0x33, 0x44};

    gtt_error_clear(&err);
    join_path(in_path, sizeof(in_path), test_tmpdir(), "junk.mp3");
    join_path(out_path, sizeof(out_path), test_tmpdir(), "junk-out.mp3");
    CHECK(test_write_file(in_path, junk, sizeof(junk)) == 0);
    /* Not decodable and not a known container: refused, never installed. */
    status = convert_expecting_failure(in_path, &err);
    CHECK_MSG(status == GTT_ERR_FORMAT, "junk gave status %d", (int)status);
    CHECK(strstr(err.message, "not MP3 or WAV") != NULL);

    /* A rate the encoder cannot produce is refused, not silently changed. */
    CHECK(make_tone_mp3(in_path, 44100, 2, 0.5, 128));
    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(in_path, GTT_OPEN_READ, &in, &err) == GTT_OK);
    CHECK(gtt_file_stream_open(out_path, GTT_OPEN_WRITE_TRUNCATE, &out, &err) == GTT_OK);
    CHECK(gtt_stream_size(in, &size) == GTT_OK);
    gtt_convert_options_init(&opts);
    opts.target_sample_rate = 12345;
    opts.target_channels = 1;
    status = gtt_convert_stream(in, 0, (uint64_t)size, out, &opts, NULL, NULL,
                                NULL, &err);
    CHECK_MSG(status == GTT_ERR_UNSUPPORTED, "an odd rate gave status %d",
              (int)status);
    gtt_stream_close(out);
    gtt_stream_close(in);

    /* An ID3 tag with nothing after it is a broken file, said plainly. */
    {
        unsigned char tag[10 + 32];
        memset(tag, 0, sizeof(tag));
        memcpy(tag, "ID3", 3);
        tag[3] = 3;
        tag[9] = 32;
        CHECK(test_write_file(in_path, tag, sizeof(tag)) == 0);
        CHECK(gtt_file_stream_open(in_path, GTT_OPEN_READ, &in, &err) == GTT_OK);
        CHECK(gtt_audio_scan_stream(in, 0, sizeof(tag), &info, &err) == GTT_OK);
        CHECK_EQ_U64(info.kind, GTT_AUDIO_MP3);
        CHECK_EQ_U64(info.has_frame, 0);
        gtt_stream_close(in);
        CHECK(convert_expecting_failure(in_path, &err) == GTT_ERR_FORMAT);
    }
}

static void test_rate_labels(void) {
    char buf[32];
    gtt_audio_rate_label(32000, buf, sizeof(buf));
    CHECK(strcmp(buf, "32") == 0);
    gtt_audio_rate_label(44100, buf, sizeof(buf));
    CHECK(strcmp(buf, "44.1") == 0);
    gtt_audio_rate_label(48000, buf, sizeof(buf));
    CHECK(strcmp(buf, "48") == 0);
    gtt_audio_rate_label(22050, buf, sizeof(buf));
    CHECK(strcmp(buf, "22.05") == 0);
    gtt_audio_rate_label(11025, buf, sizeof(buf));
    CHECK(strcmp(buf, "11.03") == 0);
    gtt_audio_rate_label(0, buf, sizeof(buf));
    CHECK(strcmp(buf, "?") == 0);

    gtt_audio_format_label(44100, 2, buf, sizeof(buf));
    CHECK(strcmp(buf, "44.1 kHz stereo") == 0);
    gtt_audio_format_label(32000, 1, buf, sizeof(buf));
    CHECK(strcmp(buf, "32 kHz mono") == 0);
}

static void test_workspace_stays_small(void) {
    /* The whole promise of the converter: a 53 MB track is not 53 MB of RAM. */
    CHECK_MSG(gtt_convert_workspace_bytes() < 256u * 1024u,
              "the converter claims %llu bytes of workspace",
              (unsigned long long)gtt_convert_workspace_bytes());
}

/* AddressSanitizer maps a shadow region and pads every allocation, so VmHWM
 * says nothing about the converter there: the number would be ASan's, not
 * ours. The workspace and window sizes are still checked above. */
#if defined(__SANITIZE_ADDRESS__)
#define GTT_TEST_HAS_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define GTT_TEST_HAS_ASAN 1
#endif
#endif

#if defined(__linux__)
static long peak_rss_kb(void) {
    FILE *f = fopen("/proc/self/status", "r");
    char line[256];
    long kb = -1;
    if (f == NULL) {
        return -1;
    }
    while (fgets(line, sizeof(line), f) != NULL) {
        if (strncmp(line, "VmHWM:", 6) == 0) {
            kb = atol(line + 6);
            break;
        }
    }
    fclose(f);
    return kb;
}

static void test_peak_rss_is_flat(void) {
    char in_path[1024];
    char out_path[1024];
    int fds[2];
    pid_t pid;

#ifdef GTT_TEST_HAS_ASAN
    printf("  (skipped: AddressSanitizer inflates VmHWM)\n");
    return;
#endif
    join_path(in_path, sizeof(in_path), test_tmpdir(), "rss-in.mp3");
    join_path(out_path, sizeof(out_path), test_tmpdir(), "rss-out.mp3");
    /* 120 s of 44.1 kHz stereo: 21 MB of PCM if anyone buffered the track. */
    CHECK(make_tone_mp3(in_path, 44100, 2, 120.0, 128));
    CHECK(pipe(fds) == 0);
    pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        gtt_convert_report report;
        gtt_status status;
        long kb;
        char text[64];
        close(fds[0]);
        convert_file(in_path, out_path, 32000, 1, &report, &status);
        kb = status == GTT_OK ? peak_rss_kb() : -1;
        snprintf(text, sizeof(text), "%ld", kb);
        if (write(fds[1], text, strlen(text)) < 0) {
            _exit(2);
        }
        close(fds[1]);
        _exit(0);
    }
    close(fds[1]);
    {
        char text[64];
        ssize_t n = read(fds[0], text, sizeof(text) - 1);
        int state = 0;
        close(fds[0]);
        waitpid(pid, &state, 0);
        CHECK(n > 0);
        if (n > 0) {
            long kb = atol(text);
            CHECK_MSG(kb > 0 && kb < 12288,
                      "peak RSS during the conversion was %ld kB", kb);
        }
    }
}
#endif

static void test_profile_reads_the_slot_header(void) {
    /* A station archive whose slots are 48 kHz stereo must be reported as
     * such; the fallback only applies when nothing parses. */
    char osw_path[1024];
    char idx_path[1024];
    char src[1024];
    char slot[1024];
    gtt_stream *osw = NULL;
    gtt_stream *idx = NULL;
    gtt_osw *archive = NULL;
    gtt_osw_profile profile;
    gtt_osw_pack_options opts;
    gtt_error err;

    gtt_error_clear(&err);
    join_path(src, sizeof(src), test_tmpdir(), "profile-src");
    join_path(osw_path, sizeof(osw_path), test_tmpdir(), "profile.osw");
    join_path(idx_path, sizeof(idx_path), test_tmpdir(), "profile.osw.idx");
    make_dir(src);
    {
        int i;
        for (i = 0; i < 3; i++) {
            char name[32];
            snprintf(name, sizeof(name), "music_%d.mp3", i);
            join_path(slot, sizeof(slot), src, name);
            CHECK(make_tone_mp3(slot, 48000, 2, 2.0, 128));
        }
        /* A small jingle below the music threshold stays out of the vote. */
        join_path(slot, sizeof(slot), src, "sound_dj.mp3");
        CHECK(make_tone_mp3(slot, 44100, 1, 0.05, 64));
    }
    gtt_osw_pack_options_init(&opts);
    opts.game_file_filter = 0; /* the slot names here are music_* */
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_WRITE_TRUNCATE, &osw, &err) == GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_WRITE_TRUNCATE, &idx, &err) == GTT_OK);
    CHECK(gtt_osw_pack_dir(src, osw, idx, &opts, &err) == GTT_OK);
    gtt_stream_close(idx);
    gtt_stream_close(osw);

    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw, &err) == GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx, &err) == GTT_OK);
    CHECK(gtt_osw_open(osw, idx, &archive, &err) == GTT_OK);
    if (archive != NULL) {
        CHECK(gtt_osw_detect_profile(archive, 16384, &profile, &err) == GTT_OK);
        CHECK_MSG(profile.found == 1, "no slot parsed");
        CHECK_EQ_U64(profile.sample_rate, 48000);
        CHECK_EQ_U64(profile.channels, 2);
        CHECK_EQ_U64(profile.slots_parsed, 3);
        CHECK_EQ_U64(profile.slots_agreeing, 3);
        gtt_osw_close(archive);
    }
    gtt_stream_close(idx);
    gtt_stream_close(osw);

    /* Nothing parsable: the fallback is mono 32 kHz and found stays 0. */
    {
        static const unsigned char junk[2000] = {0};
        gtt_osw_profile none;
        gtt_error_clear(&err);
        join_path(slot, sizeof(slot), test_tmpdir(), "junk.osw");
        CHECK(test_write_file(slot, junk, sizeof(junk)) == 0);
        gtt_osw_profile_init(&none);
        CHECK_EQ_U64(none.sample_rate, 32000);
        CHECK_EQ_U64(none.channels, 1);
        CHECK_EQ_U64(none.found, 0);
    }
}

static void test_rebuild_converts_into_the_slot_format(void) {
    /* The real-world case: a 44.1 kHz stereo track into 32 kHz mono slots. */
    char station_dir[1024];
    char tracks_dir[1024];
    char osw_path[1024];
    char idx_path[1024];
    char out_osw[1024];
    char out_idx[1024];
    char slot[1024];
    char track[1024];
    gtt_stream *osw = NULL;
    gtt_stream *idx = NULL;
    gtt_osw *archive = NULL;
    gtt_osw_pack_options popts;
    gtt_osw_rebuild_options ropts;
    gtt_osw_rebuild_estimate estimate;
    gtt_error err;
    uint32_t replaced = 0;

    gtt_error_clear(&err);
    join_path(station_dir, sizeof(station_dir), test_tmpdir(), "rebuild-src");
    join_path(tracks_dir, sizeof(tracks_dir), test_tmpdir(), "rebuild-tracks");
    join_path(osw_path, sizeof(osw_path), test_tmpdir(), "rebuild.osw");
    join_path(idx_path, sizeof(idx_path), test_tmpdir(), "rebuild.osw.idx");
    join_path(out_osw, sizeof(out_osw), test_tmpdir(), "rebuild-out.osw");
    join_path(out_idx, sizeof(out_idx), test_tmpdir(), "rebuild-out.osw.idx");
    make_dir(station_dir);
    make_dir(tracks_dir);
    {
        int i;
        for (i = 0; i < 2; i++) {
            char name[32];
            snprintf(name, sizeof(name), "music_%d.mp3", i);
            join_path(slot, sizeof(slot), station_dir, name);
            CHECK(make_tone_mp3(slot, 32000, 1, 4.0, 96));
        }
        join_path(slot, sizeof(slot), station_dir, "sound_jingle.mp3");
        CHECK(make_tone_mp3(slot, 32000, 1, 0.2, 64));
        join_path(track, sizeof(track), tracks_dir,
                  "Best Songs of Wegz part 1.mp3");
        CHECK(make_tone_mp3(track, 44100, 2, 4.0, 128));
    }
    gtt_osw_pack_options_init(&popts);
    popts.game_file_filter = 0;
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_WRITE_TRUNCATE, &osw, &err) == GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_WRITE_TRUNCATE, &idx, &err) == GTT_OK);
    CHECK(gtt_osw_pack_dir(station_dir, osw, idx, &popts, &err) == GTT_OK);
    gtt_stream_close(idx);
    gtt_stream_close(osw);

    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw, &err) == GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx, &err) == GTT_OK);
    CHECK(gtt_osw_open(osw, idx, &archive, &err) == GTT_OK);
    if (archive == NULL) {
        return;
    }

    gtt_osw_rebuild_options_init(&ropts);
    /* The synthetic slots are only a few tens of KB; on a real station the
     * 800 KiB default is what separates music from jingles. */
    ropts.replace_min_size = 20000;
    /* The station's own slots are the target: 32 kHz mono. */
    CHECK(gtt_osw_rebuild_estimate_bytes(archive, tracks_dir, &ropts, &estimate,
                                         &err) == GTT_OK);
    CHECK_EQ_U64(estimate.target_sample_rate, 32000);
    CHECK_EQ_U64(estimate.target_channels, 1);
    CHECK_MSG(estimate.profile_found == 1, "the slot profile was not detected");
    CHECK_MSG(estimate.converted == 1, "the track should be converted");
    CHECK_MSG(estimate.approximate == 1,
              "a converted size cannot be byte exact");

    {
        gtt_stream *out_osw_s = NULL;
        gtt_stream *out_idx_s = NULL;
        CHECK(gtt_file_stream_open(out_osw, GTT_OPEN_WRITE_TRUNCATE, &out_osw_s, &err) ==
              GTT_OK);
        CHECK(gtt_file_stream_open(out_idx, GTT_OPEN_WRITE_TRUNCATE, &out_idx_s, &err) ==
              GTT_OK);
        CHECK(gtt_osw_rebuild(archive, tracks_dir, out_osw_s, out_idx_s, &ropts,
                              &replaced, &err) == GTT_OK);
        gtt_stream_close(out_idx_s);
        gtt_stream_close(out_osw_s);
    }
    CHECK_EQ_U64(replaced, 2);
    gtt_osw_close(archive);
    gtt_stream_close(idx);
    gtt_stream_close(osw);

    /* Unpack the rebuilt station and measure what the game would play. */
    {
        char unpacked[1024];
        decoded out;
        join_path(unpacked, sizeof(unpacked), test_tmpdir(),
                  "rebuild-unpacked");
        CHECK(gtt_file_stream_open(out_osw, GTT_OPEN_READ, &osw, &err) ==
              GTT_OK);
        CHECK(gtt_file_stream_open(out_idx, GTT_OPEN_READ, &idx, &err) ==
              GTT_OK);
        CHECK(gtt_osw_open(osw, idx, &archive, &err) == GTT_OK);
        if (archive != NULL) {
            gtt_osw_unpack_options uopts;
            gtt_osw_unpack_options_init(&uopts);
            CHECK(gtt_osw_unpack(archive, unpacked, &uopts, &err) == GTT_OK);
            gtt_osw_close(archive);
        }
        gtt_stream_close(idx);
        gtt_stream_close(osw);

        join_path(slot, sizeof(slot), unpacked, "music_0.mp3");
        memset(&out, 0, sizeof(out));
        CHECK_MSG(measure_mp3(slot, TONE_HZ, &out), "cannot decode the slot");
        CHECK_EQ_U64(out.rate, 32000);
        CHECK_EQ_U64(out.channels, 1);
        CHECK_MSG(fabs(out.crossings_hz - TONE_HZ) < 5.0,
                  "slot pitch is %.1f Hz", out.crossings_hz);
        /* 4.0 s of audio, plus the input encoder's delay and our own tail:
         * a stretched (wrong-rate) result would be 5.5 s. */
        CHECK_MSG(fabs((double)out.samples / out.rate - 4.0) < 0.3,
                  "slot lasts %.3f s instead of 4.0 s",
                  (double)out.samples / out.rate);
        /* The jingle below the threshold must survive untouched. */
        join_path(slot, sizeof(slot), unpacked, "sound_jingle.mp3");
        CHECK_MSG(measure_mp3(slot, TONE_HZ, &out), "jingle missing");
        CHECK_EQ_U64(out.rate, 32000);
    }
}

/* ---------------------------------------------------------------- id3 */

/* Writes an ID3v2 header with a `body` byte tag body into out[0..9]. */
static void put_id3_header(unsigned char *out, unsigned body, int footer) {
    memset(out, 0, 10);
    memcpy(out, "ID3", 3);
    out[3] = 3; /* ID3v2.3 */
    out[5] = (unsigned char)(footer ? 0x10 : 0x00);
    out[6] = (unsigned char)((body >> 21) & 0x7F);
    out[7] = (unsigned char)((body >> 14) & 0x7F);
    out[8] = (unsigned char)((body >> 7) & 0x7F);
    out[9] = (unsigned char)(body & 0x7F);
}

/*
 * A cover art blob: 300 KB of JPEG-ish bytes with *single* 0xFF 0xFB sync
 * words sprinkled in, exactly the shape that used to stop the probe.
 */
static unsigned char *make_cover_art(unsigned body, unsigned *out_len) {
    unsigned char *bytes = (unsigned char *)malloc(body);
    unsigned at;

    if (bytes == NULL) {
        return NULL;
    }
    memset(bytes, 0x5A, body);
    for (at = 0; at + 4 < body; at += 997) {
        bytes[at] = 0xFF;
        bytes[at + 1] = 0xFB;
        bytes[at + 2] = 0x90;
        bytes[at + 3] = 0x00;
    }
    *out_len = body;
    return bytes;
}

/* tag || payload, written to out_path. */
static int write_tagged(const unsigned char *tag, size_t tag_len,
                        const char *payload_path, const char *out_path) {
    size_t payload_len = 0;
    unsigned char *payload = test_read_file(payload_path, &payload_len);
    unsigned char *all;
    int ok;

    if (payload == NULL || payload_len == 0) {
        free(payload);
        return 0;
    }
    all = (unsigned char *)malloc(tag_len + payload_len);
    if (all == NULL) {
        free(payload);
        return 0;
    }
    memcpy(all, tag, tag_len);
    memcpy(all + tag_len, payload, payload_len);
    ok = test_write_file(out_path, all, tag_len + payload_len) == 0;
    free(all);
    free(payload);
    return ok;
}

static void test_300kb_id3_cover(void) {
    enum { k_cover = 300000 };
    char tone[1024];
    char tagged[1024];
    char out_path[1024];
    unsigned char *cover = NULL;
    unsigned char *tag = NULL;
    unsigned char *first = NULL;
    unsigned cover_len = 0;
    size_t first_len = 0;
    gtt_stream *in = NULL;
    gtt_error err;
    gtt_audio_info info;
    gtt_audio_info prefix;
    gtt_audio_info cover_only;
    gtt_convert_report report;
    gtt_status status;
    decoded out;
    int64_t size = 0;

    gtt_error_clear(&err);
    join_path(tone, sizeof(tone), test_tmpdir(), "wegz-tone.mp3");
    join_path(tagged, sizeof(tagged), test_tmpdir(), "wegz.mp3");
    join_path(out_path, sizeof(out_path), test_tmpdir(), "wegz-out.mp3");

    CHECK(make_tone_mp3(tone, 44100, 2, 3.0, 128));
    cover = make_cover_art(k_cover, &cover_len);
    CHECK(cover != NULL);
    if (cover == NULL) {
        return;
    }
    tag = (unsigned char *)malloc(10u + cover_len);
    CHECK(tag != NULL);
    if (tag == NULL) {
        free(cover);
        return;
    }
    put_id3_header(tag, cover_len, 0);
    memcpy(tag + 10, cover, cover_len);

    /* The cover art alone must not be taken for audio. */
    memset(&cover_only, 0, sizeof(cover_only));
    gtt_audio_probe(cover, cover_len, "cover.jpg", &cover_only);
    CHECK_MSG(cover_only.has_frame == 0,
              "a lone sync word inside the cover art was accepted");

    CHECK(write_tagged(tag, 10u + cover_len, tone, tagged));

    /* A 4 KiB prefix cannot know more: this is the old failure, documented. */
    {
        unsigned char head[4096];
        FILE *f = fopen(tagged, "rb");
        size_t got = f != NULL ? fread(head, 1, sizeof(head), f) : 0;
        if (f != NULL) {
            fclose(f);
        }
        memset(&prefix, 0, sizeof(prefix));
        gtt_audio_probe(head, got, "wegz.mp3", &prefix);
        CHECK_MSG(prefix.incomplete == 1,
                  "a prefix inside the tag must be flagged incomplete");
        CHECK_EQ_U64(prefix.id3_bytes, 10u + k_cover);
        CHECK_EQ_U64(prefix.has_frame, 0);
    }

    /* The stream probe seeks past it and finds the real frames. */
    CHECK(gtt_file_stream_open(tagged, GTT_OPEN_READ, &in, &err) == GTT_OK);
    CHECK(gtt_stream_size(in, &size) == GTT_OK);
    CHECK(gtt_audio_scan_stream(in, 0, (uint64_t)size, &info, &err) == GTT_OK);
    CHECK_EQ_U64(info.kind, GTT_AUDIO_MP3);
    CHECK_MSG(info.has_frame == 1, "no frame after the tag");
    CHECK_EQ_U64(info.sample_rate, 44100);
    CHECK_EQ_U64(info.channels, 2);
    CHECK_EQ_U64(info.id3_bytes, 10u + k_cover);
    CHECK_EQ_U64(info.id3_tags, 1);
    gtt_stream_close(in);

    /* And the conversion produces slot audio, not a copy of the tag. */
    convert_file(tagged, out_path, 32000, 1, &report, &status);
    CHECK_MSG(status == GTT_OK, "converting the tagged MP3 failed (%d)",
              (int)status);
    CHECK_EQ_U64(report.converted, 1);
    CHECK_EQ_U64(report.source_id3_bytes, 10u + k_cover);
    CHECK_EQ_U64(report.source_kind, GTT_AUDIO_MP3);
    CHECK_MSG(measure_mp3(out_path, TONE_HZ, &out), "cannot decode the result");
    CHECK_EQ_U64(out.rate, 32000);
    CHECK_EQ_U64(out.channels, 1);
    CHECK_MSG(fabs((double)out.samples / out.rate - 3.0) < 0.2,
              "the result lasts %.3f s instead of 3.0 s",
              (double)out.samples / out.rate);
    CHECK_MSG(fabs(out.crossings_hz - TONE_HZ) < 5.0,
              "pitch came out at %.1f Hz", out.crossings_hz);

    /* The output carries no tag at all: the game starts on audio. */
    first = test_read_file(out_path, &first_len);
    CHECK(first != NULL && first_len > 4);
    if (first != NULL) {
        CHECK_MSG(memcmp(first, "ID3", 3) != 0,
                  "the converted payload still starts with ID3");
    }
    free(first);
    free(tag);
    free(cover);
}

static void test_stacked_id3_tags(void) {
    enum { k_body = 4096 };
    char tone[1024];
    char tagged[1024];
    char out_path[1024];
    unsigned char first_tag[10 + k_body];
    unsigned char second_tag[10 + k_body];
    unsigned char *both;
    const size_t both_len = sizeof(first_tag) + sizeof(second_tag) + 10u;
    gtt_stream *in = NULL;
    gtt_error err;
    gtt_audio_info info;
    gtt_convert_report report;
    gtt_status status;
    int64_t size = 0;

    gtt_error_clear(&err);
    join_path(tone, sizeof(tone), test_tmpdir(), "stack-tone.mp3");
    join_path(tagged, sizeof(tagged), test_tmpdir(), "stacked.mp3");
    join_path(out_path, sizeof(out_path), test_tmpdir(), "stacked-out.mp3");
    CHECK(make_tone_mp3(tone, 44100, 1, 1.0, 96));

    put_id3_header(first_tag, k_body, 0);
    memset(first_tag + 10, 0x21, k_body);
    /* The second tag sets the footer flag: 10 header + body + 10 footer. */
    put_id3_header(second_tag, k_body, 1);
    memset(second_tag + 10, 0x42, k_body);
    both = (unsigned char *)calloc(1, both_len);
    CHECK(both != NULL);
    if (both == NULL) {
        return;
    }
    memcpy(both, first_tag, sizeof(first_tag));
    memcpy(both + sizeof(first_tag), second_tag, sizeof(second_tag));
    CHECK(write_tagged(both, both_len, tone, tagged));

    CHECK(gtt_file_stream_open(tagged, GTT_OPEN_READ, &in, &err) == GTT_OK);
    CHECK(gtt_stream_size(in, &size) == GTT_OK);
    CHECK(gtt_audio_scan_stream(in, 0, (uint64_t)size, &info, &err) == GTT_OK);
    CHECK_EQ_U64(info.id3_tags, 2);
    CHECK_EQ_U64(info.id3_bytes, both_len);
    CHECK_MSG(info.has_frame == 1, "frames not found after stacked tags");
    CHECK_EQ_U64(info.channels, 1);
    gtt_stream_close(in);

    convert_file(tagged, out_path, 32000, 1, &report, &status);
    CHECK(status == GTT_OK);
    CHECK_EQ_U64(report.source_id3_bytes, both_len);
    free(both);
}

static void test_disguised_containers(void) {
    static const struct {
        const char *name;
        const char *file;
        gtt_audio_kind kind;
        const char *label;
        unsigned char bytes[12];
        size_t len;
    } cases[] = {
        {"m4a", "wegz-m4a.mp3", GTT_AUDIO_M4A, "M4A/MP4",
         {0x00, 0x00, 0x00, 0x20, 'f', 't', 'y', 'p', 'M', '4', 'A', ' '},
         12},
        {"webm", "wegz-webm.mp3", GTT_AUDIO_WEBM, "WebM/Matroska",
         {0x1A, 0x45, 0xDF, 0xA3, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
          0x00},
         12},
        {"ogg", "wegz-ogg.mp3", GTT_AUDIO_OGG, "OGG",
         {'O', 'g', 'g', 'S', 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
         12},
        {"flac", "wegz-flac.mp3", GTT_AUDIO_FLAC, "FLAC",
         {'f', 'L', 'a', 'C', 0x00, 0x00, 0x00, 0x22, 0x00, 0x00, 0x00,
          0x00},
         12},
        {"adts", "wegz-aac.mp3", GTT_AUDIO_AAC, "AAC (ADTS)",
         {0xFF, 0xF1, 0x50, 0x80, 0x00, 0x1F, 0xFC, 0x00, 0x00, 0x00, 0x00,
          0x00},
         12},
    };
    size_t i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char path[1024];
        unsigned char blob[1024];
        gtt_stream *in = NULL;
        gtt_audio_info info;
        gtt_error err;
        int64_t size = 0;
        gtt_status st;

        gtt_error_clear(&err);
        join_path(path, sizeof(path), test_tmpdir(), cases[i].file);
        memset(blob, 0x5A, sizeof(blob));
        memcpy(blob, cases[i].bytes, cases[i].len);
        CHECK(test_write_file(path, blob, sizeof(blob)) == 0);

        CHECK(gtt_file_stream_open(path, GTT_OPEN_READ, &in, &err) == GTT_OK);
        CHECK(gtt_stream_size(in, &size) == GTT_OK);
        CHECK(gtt_audio_scan_stream(in, 0, (uint64_t)size, &info, &err) ==
              GTT_OK);
        gtt_stream_close(in);
        CHECK_MSG(info.kind == cases[i].kind, "%s: detected kind %d",
                  cases[i].name, (int)info.kind);
        CHECK_MSG(strcmp(gtt_audio_kind_name(info.kind), cases[i].label) == 0,
                  "%s: kind name is '%s'", cases[i].name,
                  gtt_audio_kind_name(info.kind));
        CHECK_EQ_U64(info.has_frame, 0);

        /* A disguised file is named, not installed as raw bytes. */
        st = convert_expecting_failure(path, &err);
        CHECK_MSG(st == GTT_ERR_FORMAT, "%s: convert returned %d",
                  cases[i].name, (int)st);
        CHECK_MSG(strstr(err.message, cases[i].label) != NULL,
                  "%s: message '%s' does not name the container",
                  cases[i].name, err.message);
    }
}

/* ---------------------------------------------------------------- wav */

static void put_le32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)(v & 0xFF);
    p[1] = (unsigned char)((v >> 8) & 0xFF);
    p[2] = (unsigned char)((v >> 16) & 0xFF);
    p[3] = (unsigned char)((v >> 24) & 0xFF);
}

/* 16-bit PCM tone, so a `.wav` input reaches the encoder as real audio. */
static int make_wav_tone(const char *path, int rate, int channels,
                         double seconds) {
    uint32_t frames = (uint32_t)(seconds * (double)rate);
    uint32_t data = frames * (uint32_t)channels * 2u;
    unsigned char head[44];
    FILE *f;
    uint32_t i;

    memset(head, 0, sizeof(head));
    memcpy(head, "RIFF", 4);
    put_le32(head + 4, 36u + data);
    memcpy(head + 8, "WAVEfmt ", 8);
    put_le32(head + 16, 16);
    head[20] = 1; /* PCM */
    head[22] = (unsigned char)channels;
    put_le32(head + 24, (uint32_t)rate);
    put_le32(head + 28, (uint32_t)(rate * channels * 2));
    head[32] = (unsigned char)(channels * 2);
    head[34] = 16;
    memcpy(head + 36, "data", 4);
    put_le32(head + 40, data);

    f = fopen(path, "wb");
    if (f == NULL) {
        return 0;
    }
    if (fwrite(head, 1, sizeof(head), f) != sizeof(head)) {
        fclose(f);
        return 0;
    }
    for (i = 0; i < frames; i++) {
        int16_t v = (int16_t)(9000.0 *
                              sin(2.0 * M_PI * TONE_HZ * (double)i / (double)rate));
        int c;
        for (c = 0; c < channels; c++) {
            if (fwrite(&v, sizeof(v), 1, f) != 1) {
                fclose(f);
                return 0;
            }
        }
    }
    fclose(f);
    return 1;
}

static void test_wav_becomes_slot_audio(void) {
    char in_path[1024];
    char out_path[1024];
    gtt_convert_report report;
    gtt_status status;
    decoded out;
    gtt_audio_info info;
    gtt_stream *in = NULL;
    gtt_error err;
    int64_t size = 0;

    gtt_error_clear(&err);
    join_path(in_path, sizeof(in_path), test_tmpdir(), "tone.wav");
    join_path(out_path, sizeof(out_path), test_tmpdir(), "tone-wav-out.mp3");
    CHECK(make_wav_tone(in_path, 44100, 2, 2.0));

    CHECK(gtt_file_stream_open(in_path, GTT_OPEN_READ, &in, &err) == GTT_OK);
    CHECK(gtt_stream_size(in, &size) == GTT_OK);
    CHECK(gtt_audio_scan_stream(in, 0, (uint64_t)size, &info, &err) == GTT_OK);
    gtt_stream_close(in);
    CHECK_EQ_U64(info.kind, GTT_AUDIO_WAV);
    CHECK_EQ_U64(info.sample_rate, 44100);
    CHECK_EQ_U64(info.channels, 2);

    convert_file(in_path, out_path, 32000, 1, &report, &status);
    CHECK_MSG(status == GTT_OK, "WAV conversion failed (%d)", (int)status);
    CHECK_EQ_U64(report.converted, 1);
    CHECK_EQ_U64(report.source_kind, GTT_AUDIO_WAV);
    CHECK_MSG(measure_mp3(out_path, TONE_HZ, &out), "cannot decode the result");
    CHECK_EQ_U64(out.rate, 32000);
    CHECK_EQ_U64(out.channels, 1);
    CHECK_MSG(fabs((double)out.samples / out.rate - 2.0) < 0.2,
              "the result lasts %.3f s instead of 2.0 s",
              (double)out.samples / out.rate);
    CHECK_MSG(fabs(out.crossings_hz - TONE_HZ) < 5.0,
              "pitch came out at %.1f Hz", out.crossings_hz);
}


/*
 * A frame used to be dropped at every buffer boundary: minimp3 wipes its bit
 * reservoir when a frame looks incomplete, the next frame then fails, and the
 * old loop stepped over it as "junk". On a 53 MB track that was 43 seconds of
 * missing audio, and with small reads it was the whole track - written as a
 * "successful" install the game could not play, so the phone fell back to the
 * station inside the OBB and played vanilla radio.
 */
static void check_no_frames_dropped(size_t buffer_size, const char *label) {
    char in_path[1024];
    char out_path[1024];
    gtt_stream *in = NULL;
    gtt_stream *out = NULL;
    gtt_convert_options opts;
    gtt_convert_report report;
    gtt_error err;
    gtt_status status;
    int64_t size = 0;
    double source_seconds = 20.0;

    join_path(in_path, sizeof(in_path), test_tmpdir(), "boundary-in.mp3");
    join_path(out_path, sizeof(out_path), test_tmpdir(), "boundary-out.mp3");
    CHECK(make_tone_mp3(in_path, 44100, 2, source_seconds, 128));

    gtt_error_clear(&err);
    gtt_convert_options_init(&opts);
    opts.target_sample_rate = 32000;
    opts.target_channels = 1;
    opts.buffer_size = buffer_size;
    CHECK(gtt_file_stream_open(in_path, GTT_OPEN_READ, &in, &err) == GTT_OK);
    CHECK(gtt_file_stream_open(out_path, GTT_OPEN_WRITE_TRUNCATE, &out, &err) ==
          GTT_OK);
    gtt_stream_size(in, &size);
    status = gtt_convert_stream(in, 0, (uint64_t)size, out, &opts, &report, NULL,
                                NULL, &err);
    gtt_stream_close(out);
    gtt_stream_close(in);
    CHECK_MSG(status == GTT_OK, "%s: convert failed (%s)", label, err.message);
    CHECK_MSG(report.skipped_frames == 0, "%s: %u frames dropped as junk",
              label, (unsigned)report.skipped_frames);
    CHECK_EQ_U64(report.skipped_bytes, 0);
    {
        /* Every sample of the tone must have been decoded: the source holds
         * source_seconds * 44100, and a boundary loss shows up as a short
         * count that grows as the buffer shrinks. */
        double decoded = (double)report.samples / 44100.0;
        /* The encoder pads the tail, so allow 0.25 s; a boundary loss is at
         * least 0.4 s even at 64 KiB and grows as the buffer shrinks. */
        CHECK_MSG(fabs(decoded - source_seconds) < 0.25,
                  "%s: %.2f s decoded of %.1f s", label, decoded,
                  source_seconds);
    }
}

static void test_buffer_boundaries_keep_every_frame(void) {
    check_no_frames_dropped(64u * 1024u, "64 KiB");
    check_no_frames_dropped(4096u, "4 KiB");
    check_no_frames_dropped(2048u + 8u, "smallest allowed");
}

/* Payloads that are not real MPEG frames must fail, not be written short. */
static void test_undecodable_payload_is_refused(void) {
    char in_path[1024];
    char out_path[1024];
    gtt_stream *in = NULL;
    gtt_stream *out = NULL;
    gtt_convert_options opts;
    gtt_convert_report report;
    gtt_error err;
    gtt_status status;
    unsigned char *blob = (unsigned char *)malloc(256u * 1024u);

    CHECK(blob != NULL);
    if (blob == NULL) {
        return;
    }
    gtt_test_mp3_frames(blob, 256u * 1024u, 1);
    join_path(in_path, sizeof(in_path), test_tmpdir(), "fake-in.mp3");
    join_path(out_path, sizeof(out_path), test_tmpdir(), "fake-out.mp3");
    CHECK(test_write_file(in_path, blob, 256u * 1024u) == 0);
    free(blob);

    gtt_error_clear(&err);
    gtt_convert_options_init(&opts);
    opts.target_sample_rate = 32000;
    opts.target_channels = 1;
    CHECK(gtt_file_stream_open(in_path, GTT_OPEN_READ, &in, &err) == GTT_OK);
    CHECK(gtt_file_stream_open(out_path, GTT_OPEN_WRITE_TRUNCATE, &out, &err) ==
          GTT_OK);
    status = gtt_convert_stream(in, 0, 256u * 1024u, out, &opts, &report, NULL,
                                NULL, &err);
    gtt_stream_close(out);
    gtt_stream_close(in);
    CHECK_MSG(status == GTT_ERR_FORMAT || status == GTT_ERR_TRUNCATED,
              "undecodable payload returned %d", (int)status);
}

/* A rebuild that replaces nothing is a failure, not a silent no-op. */
static void test_rebuild_without_slots_is_refused(void) {
    char dir[1024];
    char src[1100];
    char tracks[1100];
    char osw_path[1100];
    char idx_path[1100];
    char out_path[1100];
    char out_idx_path[1100];
    gtt_stream *osw_in = NULL;
    gtt_stream *idx_in = NULL;
    gtt_stream *out = NULL;
    gtt_stream *out_idx = NULL;
    gtt_osw *osw = NULL;
    gtt_osw_rebuild_options opts;
    gtt_error err;
    gtt_status status;
    uint32_t replaced = 99;
    unsigned char small[4096];

    snprintf(dir, sizeof(dir), "%s/no-slots", test_tmpdir());
    make_dir(dir);
    snprintf(src, sizeof(src), "%s/src", dir);
    snprintf(tracks, sizeof(tracks), "%s/tracks", dir);
    make_dir(src);
    make_dir(tracks);
    snprintf(osw_path, sizeof(osw_path), "%s/MH.osw", dir);
    snprintf(idx_path, sizeof(idx_path), "%s/MH.osw.idx", dir);
    snprintf(out_path, sizeof(out_path), "%s/new.osw", dir);
    snprintf(out_idx_path, sizeof(out_idx_path), "%s/new.osw.idx", dir);

    /* One tiny slot, below the 800 KiB music threshold. */
    memset(small, 0, sizeof(small));
    {
        unsigned char index[4 + 10 + 6];
        memset(index, 0, sizeof(index));
        index[0] = 1; /* one entry */
        index[4 + 4] = (unsigned char)(sizeof(small) & 0xFF);
        index[4 + 5] = (unsigned char)((sizeof(small) >> 8) & 0xFF);
        index[4 + 8] = 6;
        memcpy(index + 14, "dj.mp3", 6);
        CHECK(test_write_file(idx_path, index, sizeof(index)) == 0);
    }
    CHECK(test_write_file(osw_path, small, sizeof(small)) == 0);

    gtt_error_clear(&err);
    CHECK(gtt_file_stream_open(osw_path, GTT_OPEN_READ, &osw_in, &err) == GTT_OK);
    CHECK(gtt_file_stream_open(idx_path, GTT_OPEN_READ, &idx_in, &err) == GTT_OK);
    CHECK_MSG(gtt_osw_open(osw_in, idx_in, &osw, &err) == GTT_OK, "%s", err.message);
    CHECK(gtt_file_stream_open(out_path, GTT_OPEN_WRITE_TRUNCATE, &out, &err) ==
          GTT_OK);
    CHECK(gtt_file_stream_open(out_idx_path, GTT_OPEN_WRITE_TRUNCATE, &out_idx,
                               &err) == GTT_OK);
    gtt_osw_rebuild_options_init(&opts);
    status = gtt_osw_rebuild(osw, tracks, out, out_idx, &opts, &replaced, &err);
    gtt_stream_close(out_idx);
    gtt_stream_close(out);
    gtt_osw_close(osw);
    gtt_stream_close(idx_in);
    gtt_stream_close(osw_in);
    CHECK_MSG(status == GTT_ERR_NOT_FOUND,
              "a rebuild with no replaced slot returned %d", (int)status);
    CHECK_EQ_U64(replaced, 0);
}

TEST_MAIN_BEGIN()

RUN(test_44100_stereo_to_32k_mono);
RUN(test_buffer_boundaries_keep_every_frame);
RUN(test_undecodable_payload_is_refused);
RUN(test_rebuild_without_slots_is_refused);
RUN(test_48000_stereo_to_32k_mono);
RUN(test_44100_stereo_to_22050_mono);
RUN(test_mono_44k_to_stereo_32k);
RUN(test_fast_path_copies_untouched);
RUN(test_fallback_target_is_32k_mono);
RUN(test_estimate_is_close_to_the_result);
RUN(test_errors);
RUN(test_300kb_id3_cover);
RUN(test_stacked_id3_tags);
RUN(test_disguised_containers);
RUN(test_wav_becomes_slot_audio);
    RUN(test_rate_labels);
RUN(test_workspace_stays_small);
#if defined(__linux__)
RUN(test_peak_rss_is_flat);
#endif
RUN(test_profile_reads_the_slot_header);
RUN(test_rebuild_converts_into_the_slot_format);
TEST_MAIN_END()
