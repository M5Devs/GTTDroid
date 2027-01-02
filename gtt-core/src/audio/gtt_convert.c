/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Slot-matched MP3 conversion, streamed.
 *
 * GTA: SA plays a station slot at the rate and channel count it was encoded
 * with, so a 44.1 kHz stereo file in a 32 kHz mono slot comes out slow and
 * pitched down. The pipeline here is decode (minimp3) -> channel map ->
 * resample (band limited, 32 taps) -> encode CBR Layer III (shine) -> write,
 * all in fixed blocks: a 53 MB track stays a few hundred kilobytes of RAM.
 *
 * The output deliberately carries no ID3 tag and no Xing/LAME info frame, so
 * the first bytes the game sees are audio.
 */

#include "gtt/gtt_convert.h"

#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_audio.h"
#include "gtt_internal.h"
#include "gtt_resample.h"
#include "gtt_wav.h"
#include "minimp3.h"
#include "shine.h"

#define GTT_CONVERT_SLACK (16u * 1024u)
#define GTT_CONVERT_JUNK_MAX (256u * 1024u)
/* A Layer III frame is at most 1440 bytes (320 kbps at 32 kHz) plus padding;
 * 2048 is a round bound that always holds a whole frame with room to spare. */
#define GTT_CONVERT_MAX_FRAME 2048u

static const int k_bitrates_mpeg1[] = {32,  40,  48,  56,  64,  80,  96,
                                       112, 128, 160, 192, 224, 256, 320};
static const int k_bitrates_lsf[] = {8,  16,  24,  32,  40,  48,  56,  64,
                                     80, 96, 112, 128, 144, 160};

void gtt_convert_options_init(gtt_convert_options *opts) {
    if (opts == NULL) {
        return;
    }
    memset(opts, 0, sizeof(*opts));
    opts->target_sample_rate = 0;
    opts->target_channels = 0;
    opts->bitrate_kbps = 0;
    opts->quality = -1;
    opts->buffer_size = GTT_DEFAULT_BUFFER_SIZE;
}

static int target_rate_of(const gtt_convert_options *opts) {
    return opts->target_sample_rate > 0 ? opts->target_sample_rate
                                        : GTT_CONVERT_FALLBACK_RATE;
}

static int target_channels_of(const gtt_convert_options *opts) {
    int ch = opts->target_channels > 0 ? opts->target_channels
                                       : GTT_CONVERT_FALLBACK_CHANNELS;
    return ch == 2 ? 2 : 1;
}

static int mpeg_version_of(int rate) {
    if (rate >= 32000) {
        return 1;
    }
    return rate >= 16000 ? 2 : 25;
}

/* The closest bitrate the encoder accepts for this rate and channel count. */
static int pick_bitrate(int rate, int channels, int requested) {
    const int *table = mpeg_version_of(rate) == 1 ? k_bitrates_mpeg1
                                                  : k_bitrates_lsf;
    const size_t count = sizeof(k_bitrates_mpeg1) / sizeof(k_bitrates_mpeg1[0]);
    const int preferred =
        channels == 1 ? (mpeg_version_of(rate) == 1 ? 96 : 64)
                      : (mpeg_version_of(rate) == 1 ? 128 : 96);
    int best = 0;
    int best_delta = 0;
    size_t i;

    if (requested > 0 && shine_check_config(rate, requested) >= 0) {
        return requested;
    }
    if (shine_check_config(rate, preferred) >= 0) {
        return preferred;
    }
    for (i = 0; i < count; i++) {
        int delta;
        if (shine_check_config(rate, table[i]) < 0) {
            continue;
        }
        delta = table[i] - (requested > 0 ? requested : preferred);
        if (delta < 0) {
            delta = -delta;
        }
        if (best == 0 || delta < best_delta) {
            best = table[i];
            best_delta = delta;
        }
    }
    return best;
}

int gtt_convert_is_passthrough(const gtt_audio_info *info,
                               const gtt_convert_options *opts) {
    gtt_convert_options defaults;

    if (info == NULL) {
        return 0;
    }
    if (opts == NULL) {
        gtt_convert_options_init(&defaults);
        opts = &defaults;
    }
    if (info->kind != GTT_AUDIO_MP3 || !info->has_frame) {
        /* A WAV is decoded and re-encoded; anything else is refused. */
        return 0;
    }
    return gtt_audio_matches(info, target_rate_of(opts),
                             target_channels_of(opts));
}

uint64_t gtt_convert_estimate_bytes(const gtt_audio_info *info,
                                    uint64_t input_bytes,
                                    const gtt_convert_options *opts) {
    gtt_convert_options defaults;
    double seconds;
    double bytes;
    int kbps;
    int source_kbps;

    if (input_bytes == 0) {
        return 0;
    }
    if (opts == NULL) {
        gtt_convert_options_init(&defaults);
        opts = &defaults;
    }
    if (gtt_convert_is_passthrough(info, opts) || info->sample_rate <= 0) {
        return input_bytes;
    }
    source_kbps = info->bitrate_kbps > 0 ? info->bitrate_kbps : 128;
    kbps = pick_bitrate(target_rate_of(opts), target_channels_of(opts),
                        opts->bitrate_kbps);
    if (kbps <= 0) {
        return input_bytes;
    }
    /* Duration from the source bitrate; a 2% margin and the encoder's flush
     * frame keep a caller that reserves this much from ever being short. */
    seconds = (double)input_bytes * 8.0 / ((double)source_kbps * 1000.0);
    bytes = seconds * (double)kbps * 1000.0 / 8.0 * 1.02 + 2048.0;
    return (uint64_t)bytes;
}

uint64_t gtt_convert_workspace_bytes(void) {
    /* read buffer + PCM frame + channel-mapped frame + resampled block +
     * encoder input block, the decoder state and the encoder state. */
    const uint64_t read = GTT_DEFAULT_BUFFER_SIZE + GTT_CONVERT_SLACK;
    const uint64_t pcm = sizeof(int16_t) * MINIMP3_MAX_SAMPLES_PER_FRAME;
    const uint64_t mapped = pcm;
    const uint64_t block = sizeof(int16_t) * SHINE_MAX_SAMPLES * 2;
    const uint64_t resampled = sizeof(int16_t) * (SHINE_MAX_SAMPLES * 2 + 64);
    const uint64_t machinery = 64u * 1024u; /* decoder + encoder state */
    return read + pcm + mapped + block + resampled + machinery;
}

/* ------------------------------------------------------------------ copy */

static gtt_status copy_payload(gtt_stream *in, uint64_t offset, uint64_t size,
                               gtt_stream *out, uint8_t *buf, size_t buf_size,
                               gtt_convert_progress_fn progress,
                               void *progress_user, uint64_t *written,
                               gtt_error *err) {
    uint64_t done = 0;
    gtt_status st;

    *written = 0;
    st = gtt_stream_seek(in, (int64_t)offset, GTT_SEEK_SET);
    while (st == GTT_OK && done < size) {
        size_t want = size - done < buf_size ? (size_t)(size - done) : buf_size;
        size_t got = 0;
        st = gtt_stream_read(in, buf, want, &got);
        if (st != GTT_OK) {
            break;
        }
        if (got == 0) {
            return gtt_error_set(err, GTT_ERR_TRUNCATED, -1,
                                 "the audio payload ends after %llu of %llu "
                                 "bytes",
                                 (unsigned long long)done,
                                 (unsigned long long)size);
        }
        st = gtt_stream_write_all(out, buf, got, err);
        if (st == GTT_OK) {
            done += got;
            *written += got;
            if (progress != NULL) {
                progress(progress_user, done, size);
            }
        }
    }
    return st;
}

/* ------------------------------------------------------------- converter */

typedef struct convert_pipe {
    shine_t enc;
    gtt_resampler rs;
    int use_resampler;
    int channels;   /* target */
    int rate;       /* target */
    int pass;       /* frames per shine_encode_buffer_interleaved call */
    int fill;       /* frames sitting in block */
    int frame_bytes;
    int16_t *block; /* pass * channels */
    int16_t *pcm;   /* one decoded frame, source layout */
    int16_t *mapped;/* one decoded frame, target channel count */
    int16_t *resample_out;
    size_t resample_cap;
    gtt_stream *out;
    gtt_convert_report *report;
    gtt_convert_progress_fn progress;
    void *progress_user;
    uint64_t done;
    uint64_t total;
} convert_pipe;

static gtt_status emit_frames(convert_pipe *p, const unsigned char *data,
                              int written, gtt_error *err) {
    gtt_status st;
    if (written < 0) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                             "the MP3 encoder ran out of memory");
    }
    if (written == 0) {
        return GTT_OK;
    }
    st = gtt_stream_write_all(p->out, data, (size_t)written, err);
    if (st != GTT_OK) {
        return st;
    }
    p->report->output_bytes += (uint64_t)written;
    if (p->frame_bytes > 0) {
        p->report->output_frames += (uint32_t)(written / p->frame_bytes);
    }
    return GTT_OK;
}

static gtt_status encode_block(convert_pipe *p, gtt_error *err) {
    int written = 0;
    unsigned char *data =
        shine_encode_buffer_interleaved(p->enc, p->block, &written);
    p->fill = 0;
    return emit_frames(p, data, written, err);
}

/* Appends `frames` target-layout frames to the encoder input block. */
static gtt_status append_frames(convert_pipe *p, const int16_t *frames,
                               size_t count, gtt_error *err) {
    size_t at = 0;
    while (at < count) {
        size_t take = (size_t)(p->pass - p->fill);
        gtt_status st;
        if (take > count - at) {
            take = count - at;
        }
        memcpy(p->block + (size_t)p->fill * (size_t)p->channels,
               frames + at * (size_t)p->channels,
               take * (size_t)p->channels * sizeof(int16_t));
        p->fill += (int)take;
        at += take;
        if (p->fill == p->pass) {
            st = encode_block(p, err);
            if (st != GTT_OK) {
                return st;
            }
        }
    }
    return GTT_OK;
}

/* Maps the decoded frame to the target channel count. */
static void map_channels(const int16_t *in, int in_ch, int16_t *out,
                         int out_ch, size_t frames) {
    size_t i;
    if (in_ch == out_ch) {
        memcpy(out, in, frames * (size_t)in_ch * sizeof(int16_t));
        return;
    }
    if (in_ch == 2 && out_ch == 1) {
        for (i = 0; i < frames; i++) {
            /* (L + R) / 2 in int32, rounded, so nothing clips. */
            int32_t sum = (int32_t)in[i * 2] + (int32_t)in[i * 2 + 1];
            out[i] = (int16_t)(sum >= 0 ? (sum + 1) / 2 : (sum - 1) / 2);
        }
        return;
    }
    if (in_ch == 1 && out_ch == 2) {
        for (i = 0; i < frames; i++) {
            out[i * 2] = in[i];
            out[i * 2 + 1] = in[i];
        }
        return;
    }
    for (i = 0; i < frames; i++) {
        int c;
        for (c = 0; c < out_ch; c++) {
            out[i * (size_t)out_ch + (size_t)c] = in[i * (size_t)in_ch];
        }
    }
}

static gtt_status handle_pcm(convert_pipe *p, const int16_t *pcm, int in_ch,
                             size_t frames, gtt_error *err) {
    gtt_status st;
    size_t mapped_frames = frames;
    const int16_t *src;

    map_channels(pcm, in_ch, p->mapped, p->channels, frames);
    src = p->mapped;
    if (p->use_resampler) {
        size_t produced = 0;
        gtt_resampler_push(&p->rs, p->mapped, frames, p->resample_out,
                           p->resample_cap, &produced);
        src = p->resample_out;
        mapped_frames = produced;
    }
    st = append_frames(p, src, mapped_frames, err);
    return st;
}

static gtt_status wav_sink(void *user, const int16_t *pcm, int channels,
                           size_t frames, gtt_error *err) {
    convert_pipe *p = (convert_pipe *)user;
    gtt_status st;

    p->report->samples += (uint64_t)frames;
    p->report->input_frames++;
    st = handle_pcm(p, pcm, channels, frames, err);
    p->done += frames;
    if (p->progress != NULL) {
        p->progress(p->progress_user, p->done, p->total);
    }
    return st;
}

/* Skips a leading ID3v2 tag inside the buffer when the caller kept it. */
static size_t skip_id3(const uint8_t *buf, size_t avail) {
    uint32_t tag;
    if (avail < 10 || memcmp(buf, "ID3", 3) != 0) {
        return 0;
    }
    tag = ((uint32_t)(buf[6] & 0x7F) << 21) | ((uint32_t)(buf[7] & 0x7F) << 14) |
          ((uint32_t)(buf[8] & 0x7F) << 7) | (uint32_t)(buf[9] & 0x7F);
    tag += 10u;
    if ((buf[5] & 0x10u) != 0) {
        tag += 10u; /* footer */
    }
    return tag < avail ? tag : avail;
}

/*
 * A conversion that decodes only part of the payload used to look like a
 * success: the slot was written short (or empty) and the game fell back to the
 * station inside the OBB, so the phone played vanilla radio. Refuse that here
 * instead, where the caller can still report a real failure.
 */
static gtt_status check_decode_health(const convert_pipe *p, uint64_t size,
                                      gtt_error *err) {
    const gtt_convert_report *report = p->report;
    uint64_t expected;
    uint64_t decoded;

    if (report->input_frames == 0) {
        return gtt_error_set(err, GTT_ERR_FORMAT, -1,
                             "no decodable MPEG frame in %llu bytes of audio",
                             (unsigned long long)size);
    }
    if (report->skipped_bytes > GTT_CONVERT_JUNK_MAX &&
        report->skipped_bytes * 100u > size * 2u) {
        return gtt_error_set(
            err, GTT_ERR_TRUNCATED, -1,
            "%llu of %llu bytes (%u frames) were not decodable",
            (unsigned long long)report->skipped_bytes,
            (unsigned long long)size, (unsigned)report->skipped_frames);
    }
    if (report->source_rate <= 0 || report->source_bitrate_kbps <= 0 ||
        report->source_is_vbr || size < 64u * 1024u) {
        return GTT_OK;
    }
    /* Duration the payload claims at its own bitrate, against what decoded.
     * A VBR stream is judged against its first frame, so stay lenient: this
     * catches a loop that lost most of the file, not a normal short tail. */
    expected = size * 8u / ((uint64_t)report->source_bitrate_kbps * 1000u);
    decoded = report->samples / (uint64_t)report->source_rate;
    if (expected > 5u && decoded * 100u < expected * 75u) {
        return gtt_error_set(err, GTT_ERR_TRUNCATED, -1,
                             "only %llu of about %llu seconds decoded",
                             (unsigned long long)decoded,
                             (unsigned long long)expected);
    }
    return GTT_OK;
}

static gtt_status run_conversion(gtt_stream *in, uint64_t offset, uint64_t size,
                                 convert_pipe *p, uint8_t *buf,
                                 size_t buf_size, gtt_error *err) {
    mp3dec_t dec;
    size_t avail = 0;
    uint64_t total = 0;
    int eof = 0;
    gtt_status st;

    mp3dec_init(&dec);
    st = gtt_stream_seek(in, (int64_t)offset, GTT_SEEK_SET);
    if (st != GTT_OK) {
        return st;
    }
    for (;;) {
        if (!eof) {
            while (avail < buf_size && total < size) {
                size_t want = size - total < buf_size - avail
                                  ? (size_t)(size - total)
                                  : buf_size - avail;
                size_t got = 0;
                st = gtt_stream_read(in, buf + avail, want, &got);
                if (st != GTT_OK) {
                    return st;
                }
                if (got == 0) {
                    eof = 1; /* short file: finish what we have */
                    break;
                }
                avail += got;
                total += got;
                if (p->progress != NULL) {
                    p->progress(p->progress_user, total, size);
                }
            }
            if (total >= size) {
                eof = 1;
            }
        }
        if (avail == 0) {
            break;
        }
        {
            size_t at = 0;
            while (at < avail) {
                mp3dec_frame_info_t info;
                size_t frame;
                int samples;

                if (at == 0) {
                    size_t skip = skip_id3(buf, avail);
                    if (skip > 0) {
                        at = skip;
                        continue;
                    }
                }
                /*
                 * minimp3 clears its bit reservoir whenever a frame looks
                 * incomplete, and the next frame then fails to decode. Never
                 * hand it less than one whole maximum frame plus a header, so
                 * a frame that straddles the buffer edge is impossible.
                 */
                if (!eof && avail - at < GTT_CONVERT_MAX_FRAME + 8u) {
                    break;
                }
                memset(&info, 0, sizeof(info));
                samples = mp3dec_decode_frame(&dec, buf + at, (int)(avail - at),
                                              p->pcm, &info);
                if (info.frame_bytes <= 0) {
                    /*
                     * No usable header here. minimp3 also returns 0 when the
                     * frame that starts here is not complete yet, so only call
                     * it junk once a whole maximum-size frame fits and it still
                     * does not parse; otherwise wait for the next read.
                     */
                    if (!eof && avail - at <= GTT_CONVERT_MAX_FRAME) {
                        break;
                    }
                    at++;
                    p->report->skipped_bytes++;
                    continue;
                }
                frame = (size_t)info.frame_bytes;
                if (samples == 0) {
                    /*
                     * A header without samples: either the frame is not
                     * complete in the buffer yet, or it is a Xing/Info frame
                     * (or a damaged one) at the end of the payload. Keeping
                     * the bytes is what stops a frame being dropped at every
                     * buffer boundary; minimp3 needs the next header too, so
                     * leave a margin before declaring the tail junk.
                     */
                    if (!eof && avail - at < frame + 8) {
                        break;
                    }
                    p->report->skipped_frames++;
                    p->report->skipped_bytes += (uint64_t)frame;
                    at += frame;
                    continue;
                }
                p->report->samples += (uint64_t)samples;
                p->report->input_frames++;
                if (p->report->source_rate == 0) {
                    p->report->source_rate = info.hz;
                    p->report->source_channels = info.channels;
                    p->report->source_bitrate_kbps = info.bitrate_kbps;
                }
                st = handle_pcm(p, p->pcm, info.channels, (size_t)samples, err);
                if (st != GTT_OK) {
                    return st;
                }
                at += frame;
            }
            if (at > 0) {
                memmove(buf, buf + at, avail - at);
                avail -= at;
            } else if (eof) {
                /* Nothing left that can be decoded. */
                avail = 0;
                break;
            }
        }
    }
    return check_decode_health(p, size, err);
}

static int frame_bytes_of(int rate, int kbps) {
    /* Layer III: 144 * bitrate / rate (MPEG-1), 72 * (MPEG-2/2.5). */
    int factor = mpeg_version_of(rate) == 1 ? 144 : 72;
    return factor * kbps * 1000 / rate;
}

gtt_status gtt_convert_stream(gtt_stream *in, uint64_t offset, uint64_t size,
                              gtt_stream *out, const gtt_convert_options *opts,
                              gtt_convert_report *report,
                              gtt_convert_progress_fn progress,
                              void *progress_user, gtt_error *err) {
    gtt_convert_options defaults;
    gtt_convert_report local;
    gtt_audio_info info;
    convert_pipe pipe;
    uint8_t *buf = NULL;
    gtt_status st;

    memset(&pipe, 0, sizeof(pipe));
    if (report == NULL) {
        memset(&local, 0, sizeof(local));
        report = &local;
    } else {
        memset(report, 0, sizeof(*report));
    }
    if (in == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid conversion arguments");
    }
    if (opts == NULL) {
        gtt_convert_options_init(&defaults);
        opts = &defaults;
    }
    if (opts->buffer_size < GTT_CONVERT_MAX_FRAME + 8u) {
        defaults = *opts;
        defaults.buffer_size = GTT_DEFAULT_BUFFER_SIZE;
        opts = &defaults;
    }
    report->target_rate = target_rate_of(opts);
    report->target_channels = target_channels_of(opts);
    report->input_bytes = size;

    st = gtt_audio_scan_stream(in, offset, size, &info, err);
    if (st != GTT_OK) {
        return st;
    }
    report->source_rate = info.sample_rate;
    report->source_channels = info.channels;
    report->source_bitrate_kbps = info.bitrate_kbps;
    report->source_is_vbr = info.is_vbr;
    report->source_kind = (int)info.kind;
    report->source_id3_bytes = info.id3_bytes;

    if (info.kind != GTT_AUDIO_MP3 && info.kind != GTT_AUDIO_WAV) {
        /* Never install bytes the game cannot decode: that is what produced a
         * track playing in slow motion. */
        return gtt_error_set(err, GTT_ERR_FORMAT, -1,
                             "the file is %s, not MP3 or WAV",
                             gtt_audio_kind_name(info.kind));
    }
    if (info.kind == GTT_AUDIO_MP3 && !info.has_frame) {
        return gtt_error_set(err, GTT_ERR_FORMAT, -1,
                             "no MPEG frame after %llu bytes of ID3 tag",
                             (unsigned long long)info.id3_bytes);
    }
    /* The tag is skipped by seeking, so its size never reaches a buffer. */
    offset += info.id3_bytes;
    size -= info.id3_bytes;
    if (gtt_convert_is_passthrough(&info, opts)) {
        buf = (uint8_t *)malloc(opts->buffer_size);
        if (buf == NULL) {
            return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1,
                                 "out of memory");
        }
        report->target_rate = info.sample_rate;
        report->target_channels = info.channels;
        st = copy_payload(in, offset, size, out, buf, opts->buffer_size,
                          progress, progress_user, &report->output_bytes, err);
        free(buf);
        return st;
    }

    report->target_bitrate_kbps =
        pick_bitrate(report->target_rate, report->target_channels,
                     opts->bitrate_kbps);
    if (report->target_bitrate_kbps <= 0) {
        return gtt_error_set(err, GTT_ERR_UNSUPPORTED, -1,
                             "the encoder cannot produce %d Hz at any bitrate",
                             report->target_rate);
    }
    {
        shine_config_t cfg;
        shine_set_config_mpeg_defaults(&cfg.mpeg);
        cfg.wave.channels = report->target_channels;
        cfg.wave.samplerate = report->target_rate;
        cfg.mpeg.mode =
            report->target_channels == 1 ? SHINE_MONO : SHINE_JOINT_STEREO;
        cfg.mpeg.bitrate = report->target_bitrate_kbps;
        cfg.mpeg.quality = opts->quality >= 0 ? opts->quality : 1;
        if (cfg.mpeg.quality > SHINE_QUALITY_MAX) {
            cfg.mpeg.quality = SHINE_QUALITY_MAX;
        }
        pipe.enc = shine_initialise(&cfg);
    }
    if (pipe.enc == NULL) {
        return gtt_error_set(err, GTT_ERR_UNSUPPORTED, -1,
                             "cannot encode %d Hz %d ch at %d kbps",
                             report->target_rate, report->target_channels,
                             report->target_bitrate_kbps);
    }

    pipe.channels = report->target_channels;
    pipe.rate = report->target_rate;
    pipe.pass = shine_samples_per_pass(pipe.enc);
    if (pipe.pass <= 0 || pipe.pass > SHINE_MAX_SAMPLES) {
        pipe.pass = SHINE_MAX_SAMPLES;
    }
    pipe.out = out;
    pipe.report = report;
    pipe.progress = progress;
    pipe.progress_user = progress_user;
    pipe.total = size;
    pipe.frame_bytes = frame_bytes_of(pipe.rate, report->target_bitrate_kbps);
    pipe.use_resampler =
        info.sample_rate != 0 && info.sample_rate != pipe.rate;
    if (pipe.use_resampler &&
        !gtt_resampler_init(&pipe.rs, info.sample_rate, pipe.rate,
                            pipe.channels)) {
        st = gtt_error_set(err, GTT_ERR_UNSUPPORTED, -1,
                           "cannot resample %d Hz to %d Hz", info.sample_rate,
                           pipe.rate);
        goto cleanup;
    }
    pipe.resample_cap =
        gtt_resampler_max_output(&pipe.rs, (size_t)SHINE_MAX_SAMPLES) + 8;
    pipe.block = (int16_t *)malloc(sizeof(int16_t) * (size_t)pipe.pass *
                                   (size_t)pipe.channels);
    pipe.pcm = (int16_t *)malloc(sizeof(int16_t) *
                                 MINIMP3_MAX_SAMPLES_PER_FRAME);
    pipe.mapped = (int16_t *)malloc(sizeof(int16_t) *
                                    MINIMP3_MAX_SAMPLES_PER_FRAME);
    pipe.resample_out =
        (int16_t *)malloc(sizeof(int16_t) * pipe.resample_cap *
                          (size_t)pipe.channels);
    buf = (uint8_t *)malloc(opts->buffer_size + GTT_CONVERT_SLACK);
    if (pipe.block == NULL || pipe.pcm == NULL || pipe.mapped == NULL ||
        pipe.resample_out == NULL || buf == NULL) {
        st = gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
        goto cleanup;
    }

    if (info.kind == GTT_AUDIO_WAV) {
        gtt_wav_info wav;
        st = gtt_wav_scan(in, offset, size, &wav, err);
        if (st == GTT_OK) {
            /* One decoder frame at a time: pcm/mapped/resample buffers are
             * sized for MINIMP3_MAX_SAMPLES_PER_FRAME samples. */
            size_t frames_max =
                (size_t)MINIMP3_MAX_SAMPLES_PER_FRAME / (size_t)wav.channels;
            size_t read = (size_t)wav.block_align * frames_max;
            if (read > opts->buffer_size) {
                read = opts->buffer_size;
            }
            pipe.total = wav.data_size;
            st = gtt_wav_decode(in, &wav, wav_sink, &pipe, buf, read,
                                pipe.pcm,
                                (size_t)MINIMP3_MAX_SAMPLES_PER_FRAME, NULL,
                                err);
        }
    } else {
        st = run_conversion(in, offset, size, &pipe, buf, opts->buffer_size,
                            err);
    }
    if (st != GTT_OK) {
        goto cleanup;
    }
    if (report->input_frames == 0) {
        st = gtt_error_set(err, GTT_ERR_FORMAT, -1,
                           "the track contains no decodable MPEG frame");
        goto cleanup;
    }
    if (pipe.use_resampler) {
        size_t produced = 0;
        gtt_resampler_flush(&pipe.rs, pipe.resample_out, pipe.resample_cap,
                            &produced);
        st = append_frames(&pipe, pipe.resample_out, produced, err);
        if (st != GTT_OK) {
            goto cleanup;
        }
    }
    if (pipe.fill > 0) {
        /* Pad the last block: the encoder needs a whole pass, and the flush
         * below keeps the tail. */
        memset(pipe.block + (size_t)pipe.fill * (size_t)pipe.channels, 0,
               (size_t)(pipe.pass - pipe.fill) * (size_t)pipe.channels *
                   sizeof(int16_t));
        pipe.fill = pipe.pass;
        st = encode_block(&pipe, err);
        if (st != GTT_OK) {
            goto cleanup;
        }
    }
    {
        int written = 0;
        unsigned char *data = shine_flush(pipe.enc, &written);
        st = emit_frames(&pipe, data, written, err);
        if (st != GTT_OK) {
            goto cleanup;
        }
    }
    report->converted = 1;
    if (report->samples > 0 && info.sample_rate > 0) {
        gtt_log(opts->log, opts->log_user, GTT_LOG_INFO,
                "converted %d Hz %d ch -> %d Hz %d ch (%d kbps), %.1f s",
                info.sample_rate, info.channels, report->target_rate,
                report->target_channels, report->target_bitrate_kbps,
                (double)report->samples / (double)info.sample_rate);
    }

cleanup:
    if (pipe.enc != NULL) {
        shine_close(pipe.enc);
    }
    free(pipe.block);
    free(pipe.pcm);
    free(pipe.mapped);
    free(pipe.resample_out);
    free(buf);
    return st;
}
