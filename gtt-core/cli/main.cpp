/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * gtt-cli: thin command-line front end used for local testing. It only wires
 * gtt-core calls together; all real work happens inside the library.
 */

#include <cinttypes>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>

#include "gtt/gtt.h"
#include "gtt/gtt_crc32.h"
#include "gtt/gtt_error.h"
#include "gtt/gtt_file.h"
#include "gtt/gtt_io.h"
#include "gtt/gtt_osw.h"
#include "gtt/gtt_zip.h"

namespace {

constexpr int kExitOk = 0;
constexpr int kExitUsage = 1;
constexpr int kExitFailure = 2;

void print_usage() {
    std::printf(
        "gtt-cli %s - GTTDroid command line tools\n"
        "\n"
        "Usage:\n"
        "  gtt-cli zip list <archive>\n"
        "  gtt-cli zip extract <archive> <entry> <output-file>\n"
        "  gtt-cli zip replace <archive> <entry> <input-file>\n"
        "  gtt-cli zip compact <archive> <output-archive>\n"
        "  gtt-cli osw info <archive.osw> <archive.osw.idx|- for none>\n"
        "  gtt-cli osw list <archive.osw> [archive.osw.idx]\n"
        "  gtt-cli osw pack [--all] [--no-mp3] [--no-wav] [--no-strip-id3] "
        "<src-dir> <out.osw>\n"
        "  gtt-cli osw profile [--min-size N] "
        "<archive.osw> <archive.osw.idx|- for none>\n"
        "  gtt-cli osw convert [--rate N] [--channels N] [--bitrate N] "
        "<in.mp3> <out.mp3>\n"
        "  gtt-cli osw apply [--min-size N] [--no-strip-id3] [--no-dedupe] "
        "[--auto|--rate N] [--channels N] [--bitrate N] [--no-match] "
        "<original.osw> <original.osw.idx> <tracks-dir> <out.osw>\n"
        "  gtt-cli osw estimate [--min-size N] [--auto|--rate N] "
        "[--channels N] [--no-match] "
        "<original.osw> <original.osw.idx> <tracks-dir>\n"
        "  gtt-cli osw unpack [--force] <archive.osw> <archive.osw.idx> "
        "<out-dir>\n"
        "  gtt-cli crc32 <file>\n",
        gtt_version_string());
}

int fail(const std::string &what, gtt_status st, const gtt_error &err) {
    std::fprintf(stderr, "error: %s: %s (%s)\n", what.c_str(),
                 err.message[0] != '\0' ? err.message
                                        : gtt_status_message(st),
                 gtt_status_name(st));
    return kExitFailure;
}

const char *method_name(uint16_t method) {
    switch (method) {
        case GTT_ZIP_METHOD_STORE:
            return "store";
        case GTT_ZIP_METHOD_DEFLATE:
            return "deflate";
        default:
            return "other";
    }
}

void log_to_stderr(void *, gtt_log_level level, const char *message) {
    const char *tag = "info";
    if (level == GTT_LOG_DEBUG && std::getenv("GTT_CLI_DEBUG") == nullptr) {
        return;
    }
    if (level == GTT_LOG_WARNING) {
        tag = "warning";
    } else if (level == GTT_LOG_ERROR) {
        tag = "error";
    } else if (level == GTT_LOG_DEBUG) {
        tag = "debug";
    }
    std::fprintf(stderr, "%s: %s\n", tag, message);
}

int cmd_zip_list(const char *path) {
    gtt_stream *stream = nullptr;
    gtt_zip *zip = nullptr;
    gtt_error err{};
    gtt_status st = gtt_file_stream_open(path, GTT_OPEN_READ, &stream, &err);
    if (st != GTT_OK) {
        return fail(path, st, err);
    }
    st = gtt_zip_open(stream, 0, &zip, &err);
    if (st != GTT_OK) {
        gtt_stream_close(stream);
        return fail(path, st, err);
    }
    std::printf("%-8s %-8s %10s %10s %10s  %s\n", "index", "method",
                "size", "crc32", "offset", "name");
    for (size_t i = 0; i < gtt_zip_count(zip); ++i) {
        const gtt_zip_entry *e = gtt_zip_entry_at(zip, i);
        std::printf("%-8zu %-8s %10" PRIu32 " %10" PRIX32 " %10" PRIu64
                    "  %s\n",
                    i, method_name(e->method), e->compressed_size, e->crc32,
                    e->data_offset, e->name);
    }
    gtt_zip_close(zip);
    gtt_stream_close(stream);
    return kExitOk;
}

int cmd_zip_extract(const char *path, const char *entry, const char *out_path) {
    gtt_stream *stream = nullptr;
    gtt_stream *out = nullptr;
    gtt_zip *zip = nullptr;
    gtt_error err{};
    gtt_status st = gtt_file_stream_open(path, GTT_OPEN_READ, &stream, &err);
    if (st != GTT_OK) {
        return fail(path, st, err);
    }
    st = gtt_zip_open(stream, 0, &zip, &err);
    if (st == GTT_OK) {
        st = gtt_file_stream_open(out_path, GTT_OPEN_WRITE_TRUNCATE, &out, &err);
    }
    if (st == GTT_OK) {
        st = gtt_zip_extract(zip, entry, out, &err);
    }
    if (out != nullptr) {
        gtt_stream_close(out);
    }
    gtt_zip_close(zip);
    gtt_stream_close(stream);
    if (st != GTT_OK) {
        return fail(entry, st, err);
    }
    std::printf("extracted %s -> %s\n", entry, out_path);
    return kExitOk;
}

int cmd_zip_replace(const char *path, const char *entry,
                    const char *input_path) {
    gtt_stream *stream = nullptr;
    gtt_stream *input = nullptr;
    gtt_zip *zip = nullptr;
    gtt_error err{};
    int64_t size = 0;
    gtt_status st = gtt_file_size(input_path, &size, &err);
    if (st == GTT_OK) {
        st = gtt_file_stream_open(path, GTT_OPEN_READ_WRITE, &stream, &err);
    }
    if (st == GTT_OK) {
        st = gtt_zip_open(stream, 1, &zip, &err);
    }
    if (st == GTT_OK) {
        st = gtt_file_stream_open(input_path, GTT_OPEN_READ, &input, &err);
    }
    if (st == GTT_OK) {
        st = gtt_zip_replace(zip, entry, input, size, &err);
    }
    if (input != nullptr) {
        gtt_stream_close(input);
    }
    gtt_zip_close(zip);
    if (stream != nullptr) {
        gtt_stream_close(stream);
    }
    if (st != GTT_OK) {
        return fail(entry, st, err);
    }
    std::printf("replaced %s with %s (%" PRId64 " bytes)\n", entry, input_path,
                size);
    return kExitOk;
}

int cmd_zip_compact(const char *path, const char *out_path) {
    gtt_stream *stream = nullptr;
    gtt_stream *out = nullptr;
    gtt_zip *zip = nullptr;
    gtt_error err{};
    gtt_status st = gtt_file_stream_open(path, GTT_OPEN_READ, &stream, &err);
    if (st == GTT_OK) {
        st = gtt_zip_open(stream, 0, &zip, &err);
    }
    if (st == GTT_OK) {
        st = gtt_file_stream_open(out_path, GTT_OPEN_WRITE_TRUNCATE, &out, &err);
    }
    if (st == GTT_OK) {
        st = gtt_zip_compact(zip, out, &err);
    }
    if (out != nullptr) {
        gtt_stream_close(out);
    }
    gtt_zip_close(zip);
    if (stream != nullptr) {
        gtt_stream_close(stream);
    }
    if (st != GTT_OK) {
        return fail(path, st, err);
    }
    int64_t size = 0;
    gtt_file_size(out_path, &size, nullptr);
    std::printf("compacted %s -> %s (%" PRId64 " bytes)\n", path, out_path,
                size);
    return kExitOk;
}

/* "-" means "this .osw has no companion index". */
const char *no_idx(const char *path) {
    return (path != nullptr && path[0] == '-' && path[1] == '\0') ? nullptr
                                                                  : path;
}

int cmd_osw_open(const char *osw_path, const char *idx_path, gtt_osw **out,
                 gtt_stream **osw_stream, gtt_stream **idx_stream,
                 gtt_error *err) {
    gtt_status st =
        gtt_file_stream_open(osw_path, GTT_OPEN_READ, osw_stream, err);
    if (st != GTT_OK) {
        return fail(osw_path, st, *err);
    }
    if (idx_path == nullptr) {
        /* Vanilla OBB archive: no .osw.idx, the ZIP directory is enough. */
        st = gtt_osw_open_zip(*osw_stream, out, err);
        if (st != GTT_OK) {
            gtt_stream_close(*osw_stream);
            *osw_stream = nullptr;
            return fail(osw_path, st, *err);
        }
        *idx_stream = nullptr;
        return kExitOk;
    }
    st = gtt_file_stream_open(idx_path, GTT_OPEN_READ, idx_stream, err);
    if (st != GTT_OK) {
        gtt_stream_close(*osw_stream);
        *osw_stream = nullptr;
        return fail(idx_path, st, *err);
    }
    st = gtt_osw_open(*osw_stream, *idx_stream, out, err);
    if (st != GTT_OK) {
        gtt_stream_close(*idx_stream);
        gtt_stream_close(*osw_stream);
        *idx_stream = nullptr;
        *osw_stream = nullptr;
        return fail(osw_path, st, *err);
    }
    return kExitOk;
}

int cmd_osw_info(const char *osw_path, const char *idx_path) {
    gtt_stream *osw_stream = nullptr;
    gtt_stream *idx_stream = nullptr;
    gtt_osw *osw = nullptr;
    gtt_error err{};
    int rc = cmd_osw_open(osw_path, idx_path, &osw, &osw_stream, &idx_stream,
                          &err);
    if (rc != kExitOk) {
        return rc;
    }
    const char *layout = "unknown";
    if (gtt_osw_layout_of(osw) == GTT_OSW_LAYOUT_CONCATENATED) {
        layout = "concatenated";
    } else if (gtt_osw_layout_of(osw) == GTT_OSW_LAYOUT_STORE_ZIP) {
        layout = "store-zip";
    }
    int64_t size = 0;
    gtt_stream_size(osw_stream, &size);
    std::printf("archive:  %s\n", osw_path);
    std::printf("layout:   %s\n", layout);
    std::printf("size:     %" PRId64 " bytes\n", size);
    std::printf("declared: %" PRIu32 " entries\n", gtt_osw_declared_count(osw));
    std::printf("parsed:   %zu entries\n", gtt_osw_count(osw));
    gtt_osw_close(osw);
    gtt_stream_close(idx_stream);
    gtt_stream_close(osw_stream);
    return kExitOk;
}

int cmd_osw_list(const char *osw_path, const char *idx_path) {
    gtt_stream *osw_stream = nullptr;
    gtt_stream *idx_stream = nullptr;
    gtt_osw *osw = nullptr;
    gtt_error err{};
    int rc = cmd_osw_open(osw_path, idx_path, &osw, &osw_stream, &idx_stream,
                          &err);
    if (rc != kExitOk) {
        return rc;
    }
    std::printf("%-8s %10s %10s %10s  %s\n", "index", "offset", "size",
                "crc32", "name");
    for (size_t i = 0; i < gtt_osw_count(osw); ++i) {
        const gtt_osw_entry *e = gtt_osw_entry_at(osw, i);
        if (e->has_crc) {
            std::printf("%-8zu %10" PRIu64 " %10" PRIu32 " %10" PRIX32
                        "  %s\n",
                        i, e->offset, e->size, e->crc32, e->name);
        } else {
            std::printf("%-8zu %10" PRIu64 " %10" PRIu32 " %10s  %s\n", i,
                        e->offset, e->size, "-", e->name);
        }
    }
    gtt_osw_close(osw);
    gtt_stream_close(idx_stream);
    gtt_stream_close(osw_stream);
    return kExitOk;
}

int cmd_osw_pack(int argc, char **argv) {
    bool all = false;
    bool no_mp3 = false;
    bool no_wav = false;
    bool strip_id3 = true;
    int i = 0;
    for (; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--all") {
            all = true;
        } else if (arg == "--no-mp3") {
            no_mp3 = true;
        } else if (arg == "--no-wav") {
            no_wav = true;
        } else if (arg == "--strip-id3") {
            strip_id3 = true;
        } else if (arg == "--no-strip-id3") {
            strip_id3 = false;
        } else if (!arg.empty() && arg[0] == '-') {
            std::fprintf(stderr, "error: unknown option %s\n", arg.c_str());
            return kExitUsage;
        } else {
            break;
        }
    }
    if (argc - i != 2) {
        std::fprintf(stderr,
                     "error: osw pack needs <src-dir> and <out.osw>\n");
        return kExitUsage;
    }
    const char *src = argv[i];
    std::string osw_path = argv[i + 1];
    std::string idx_path = osw_path + ".idx";

    gtt_stream *osw_stream = nullptr;
    gtt_stream *idx_stream = nullptr;
    gtt_error err{};
    gtt_osw_pack_options opts;
    gtt_osw_pack_options_init(&opts);
    opts.game_file_filter = all ? 0 : 1;
    opts.allow_mp3 = !no_mp3;
    opts.allow_wav = !no_wav;
    opts.strip_id3 = strip_id3 ? 1 : 0;
    opts.log = log_to_stderr;

    gtt_status st = gtt_file_stream_open(osw_path.c_str(),
                                         GTT_OPEN_WRITE_TRUNCATE, &osw_stream,
                                         &err);
    if (st == GTT_OK) {
        st = gtt_file_stream_open(idx_path.c_str(), GTT_OPEN_WRITE_TRUNCATE,
                                  &idx_stream, &err);
    }
    if (st == GTT_OK) {
        st = gtt_osw_pack_dir(src, osw_stream, idx_stream, &opts, &err);
    }
    if (idx_stream != nullptr) {
        gtt_stream_close(idx_stream);
    }
    if (osw_stream != nullptr) {
        gtt_stream_close(osw_stream);
    }
    if (st != GTT_OK) {
        return fail(src, st, err);
    }
    std::printf("packed %s -> %s (+ .idx)\n", src, osw_path.c_str());
    return kExitOk;
}

/* Shared --auto / --rate / --channels / --bitrate / --no-match parsing. */
bool parse_format_option(const std::string &arg, int argc, char **argv, int &i,
                         gtt_osw_rebuild_options &opts) {
    if (arg == "--auto") {
        opts.target_sample_rate = 0;
        opts.target_channels = 0;
        opts.match_slot_audio = 1;
    } else if (arg == "--no-match") {
        opts.match_slot_audio = 0;
    } else if (arg == "--rate" && i + 1 < argc) {
        opts.target_sample_rate = std::atoi(argv[++i]);
    } else if (arg == "--channels" && i + 1 < argc) {
        opts.target_channels = std::atoi(argv[++i]);
    } else if (arg == "--bitrate" && i + 1 < argc) {
        opts.bitrate_kbps = std::atoi(argv[++i]);
    } else {
        return false;
    }
    return true;
}

int cmd_osw_profile(int argc, char **argv) {
    uint64_t min_size = 0;
    int i = 0;
    for (; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--min-size" && i + 1 < argc) {
            min_size = std::strtoull(argv[++i], nullptr, 10);
        } else if (!arg.empty() && arg[0] == '-') {
            std::fprintf(stderr, "error: unknown option %s\n", arg.c_str());
            return kExitUsage;
        } else {
            break;
        }
    }
    if (argc - i != 2) {
        std::fprintf(stderr,
                     "error: osw profile needs <archive.osw> "
                     "<archive.osw.idx|- for none>\n");
        return kExitUsage;
    }
    gtt_stream *osw_stream = nullptr;
    gtt_stream *idx_stream = nullptr;
    gtt_osw *osw = nullptr;
    gtt_error err{};
    int rc = cmd_osw_open(argv[i], no_idx(argv[i + 1]), &osw, &osw_stream,
                          &idx_stream, &err);
    if (rc != kExitOk) {
        return rc;
    }
    gtt_osw_profile profile;
    gtt_status st = gtt_osw_detect_profile(osw, min_size, &profile, &err);
    gtt_osw_close(osw);
    gtt_stream_close(idx_stream);
    gtt_stream_close(osw_stream);
    if (st != GTT_OK) {
        return fail(argv[i], st, err);
    }
    char label[64];
    char rate[16];
    gtt_audio_format_label(profile.sample_rate, profile.channels, label,
                           sizeof(label));
    gtt_audio_rate_label(profile.sample_rate, rate, sizeof(rate));
    std::printf("slots:    %" PRIu32 " at or above the threshold, "
                "%" PRIu32 " parsed\n",
                profile.slots_seen, profile.slots_parsed);
    std::printf("detected: %s (%" PRIu32 " slots agree, %s)\n",
                profile.found ? label : "nothing parseable", 
                profile.slots_agreeing,
                profile.slot_name != nullptr ? profile.slot_name : "-");
    std::printf("target:   %d Hz %d ch%s\n", profile.sample_rate,
                profile.channels,
                profile.found ? "" : " (mono 32 kHz fallback)");
    std::printf("bitrate:  %d kbps\n", profile.bitrate_kbps);
    return kExitOk;
}

int cmd_osw_convert(int argc, char **argv) {
    gtt_convert_options opts;
    gtt_convert_options_init(&opts);
    int i = 0;
    for (; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--rate" && i + 1 < argc) {
            opts.target_sample_rate = std::atoi(argv[++i]);
        } else if (arg == "--channels" && i + 1 < argc) {
            opts.target_channels = std::atoi(argv[++i]);
        } else if (arg == "--bitrate" && i + 1 < argc) {
            opts.bitrate_kbps = std::atoi(argv[++i]);
        } else if (!arg.empty() && arg[0] == '-') {
            std::fprintf(stderr, "error: unknown option %s\n", arg.c_str());
            return kExitUsage;
        } else {
            break;
        }
    }
    if (argc - i != 2) {
        std::fprintf(stderr, "error: osw convert needs <in.mp3> <out.mp3>\n");
        return kExitUsage;
    }
    gtt_stream *in = nullptr;
    gtt_stream *out = nullptr;
    gtt_error err{};
    int64_t size = 0;
    gtt_status st = gtt_file_stream_open(argv[i], GTT_OPEN_READ, &in, &err);
    if (st == GTT_OK) {
        st = gtt_file_stream_open(argv[i + 1], GTT_OPEN_WRITE_TRUNCATE, &out,
                                  &err);
    }
    if (st == GTT_OK) {
        st = gtt_stream_size(in, &size);
    }
    gtt_convert_report report{};
    if (st == GTT_OK) {
        opts.log = log_to_stderr;
        st = gtt_convert_stream(in, 0, static_cast<uint64_t>(size), out, &opts,
                                &report, nullptr, nullptr, &err);
    }
    if (out != nullptr) {
        gtt_stream_close(out);
    }
    if (in != nullptr) {
        gtt_stream_close(in);
    }
    if (st != GTT_OK) {
        return fail(argv[i], st, err);
    }
    std::printf("%d Hz %d ch %d kbps -> %d Hz %d ch %d kbps%s\n"
                "frames %" PRIu32 " -> %" PRIu32 ", %.2f s, "
                "%" PRIu64 " -> %" PRIu64 " bytes\n",
                report.source_rate, report.source_channels,
                report.source_bitrate_kbps, report.target_rate,
                report.target_channels, report.target_bitrate_kbps,
                report.converted ? " (converted)" : " (copied, already matches)",
                report.input_frames, report.output_frames,
                report.source_rate > 0
                    ? static_cast<double>(report.samples) / report.source_rate
                    : 0.0,
                report.input_bytes, report.output_bytes);
    return kExitOk;
}

int cmd_osw_apply(int argc, char **argv) {
    bool strip_id3 = true;
    bool dedupe = true;
    uint64_t min_size = 0;
    gtt_osw_rebuild_options format_opts;
    gtt_osw_rebuild_options_init(&format_opts);
    int i = 0;
    for (; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--strip-id3") {
            strip_id3 = true;
        } else if (arg == "--no-strip-id3") {
            strip_id3 = false;
        } else if (arg == "--no-dedupe") {
            dedupe = false;
        } else if (arg == "--min-size" && i + 1 < argc) {
            min_size = std::strtoull(argv[++i], nullptr, 10);
        } else if (parse_format_option(arg, argc, argv, i, format_opts)) {
            continue;
        } else if (!arg.empty() && arg[0] == '-') {
            std::fprintf(stderr, "error: unknown option %s\n", arg.c_str());
            return kExitUsage;
        } else {
            break;
        }
    }
    if (argc - i != 4) {
        std::fprintf(stderr,
                     "error: osw apply needs <original.osw> <original.osw.idx> "
                     "<tracks-dir> <out.osw>\n");
        return kExitUsage;
    }
    gtt_stream *osw_stream = nullptr;
    gtt_stream *idx_stream = nullptr;
    gtt_stream *out_stream = nullptr;
    gtt_stream *out_idx_stream = nullptr;
    gtt_osw *osw = nullptr;
    gtt_error err{};
    const char *idx_arg = no_idx(argv[i + 1]);
    int rc = cmd_osw_open(argv[i], idx_arg, &osw, &osw_stream, &idx_stream,
                          &err);
    if (rc != kExitOk) {
        return rc;
    }
    const std::string out_path = argv[i + 3];
    const std::string out_idx_path = out_path + ".idx";
    gtt_status st = gtt_file_stream_open(out_path.c_str(),
                                         GTT_OPEN_WRITE_TRUNCATE, &out_stream,
                                         &err);
    if (st == GTT_OK) {
        st = gtt_file_stream_open(out_idx_path.c_str(),
                                  GTT_OPEN_WRITE_TRUNCATE, &out_idx_stream,
                                  &err);
    }
    gtt_osw_rebuild_options opts;
    gtt_osw_rebuild_options_init(&opts);
    if (min_size != 0) {
        opts.replace_min_size = min_size;
    }
    opts.strip_id3 = strip_id3 ? 1 : 0;
    opts.dedupe_tracks = dedupe ? 1 : 0;
    opts.match_slot_audio = format_opts.match_slot_audio;
    opts.target_sample_rate = format_opts.target_sample_rate;
    opts.target_channels = format_opts.target_channels;
    opts.bitrate_kbps = format_opts.bitrate_kbps;
    opts.log = log_to_stderr;
    uint32_t replaced = 0;
    if (st == GTT_OK) {
        st = gtt_osw_rebuild(osw, argv[i + 2], out_stream, out_idx_stream, &opts,
                             &replaced, &err);
    }
    if (out_idx_stream != nullptr) {
        gtt_stream_close(out_idx_stream);
    }
    if (out_stream != nullptr) {
        gtt_stream_close(out_stream);
    }
    const size_t entries = gtt_osw_count(osw);
    gtt_osw_close(osw);
    gtt_stream_close(idx_stream);
    gtt_stream_close(osw_stream);
    if (st != GTT_OK) {
        return fail(argv[i + 3], st, err);
    }
    /* The forced target is 0 under --auto; the estimate knows what the
     * station's own slots play at, so report that instead of zeros. */
    gtt_osw_rebuild_estimate summary{};
    {
        gtt_stream *probe = nullptr;
        gtt_stream *probe_idx = nullptr;
        gtt_osw *probe_osw = nullptr;
        gtt_error probe_err{};
        if (cmd_osw_open(argv[i], idx_arg, &probe_osw, &probe, &probe_idx,
                         &probe_err) == kExitOk) {
            gtt_osw_rebuild_estimate_bytes(probe_osw, argv[i + 2], &opts,
                                           &summary, &probe_err);
            gtt_osw_close(probe_osw);
            gtt_stream_close(probe_idx);
            gtt_stream_close(probe);
        }
    }
    const int play_rate = opts.target_sample_rate > 0
                              ? opts.target_sample_rate
                              : summary.target_sample_rate;
    const int play_channels = opts.target_channels > 0
                                  ? opts.target_channels
                                  : summary.target_channels;
    std::printf("applied %s -> %s (%u of %lu slots replaced, %u converted)\n"
                "slots play %d Hz %d ch%s\n",
                argv[i + 2], out_path.c_str(), replaced,
                static_cast<unsigned long>(entries),
                static_cast<unsigned>(summary.converted), play_rate,
                play_channels,
                opts.match_slot_audio ? " (matched to the station)"
                                      : " (copied as-is)");
    return kExitOk;
}

int cmd_osw_estimate(int argc, char **argv) {
    uint64_t min_size = 0;
    gtt_osw_rebuild_options format_opts;
    gtt_osw_rebuild_options_init(&format_opts);
    int i = 0;
    for (; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--min-size" && i + 1 < argc) {
            min_size = std::strtoull(argv[++i], nullptr, 10);
        } else if (parse_format_option(arg, argc, argv, i, format_opts)) {
            continue;
        } else if (!arg.empty() && arg[0] == '-') {
            std::fprintf(stderr, "error: unknown option %s\n", arg.c_str());
            return kExitUsage;
        } else {
            break;
        }
    }
    if (argc - i != 3) {
        std::fprintf(stderr,
                     "error: osw estimate needs <original.osw> "
                     "<original.osw.idx> <tracks-dir>\n");
        return kExitUsage;
    }
    gtt_stream *osw_stream = nullptr;
    gtt_stream *idx_stream = nullptr;
    gtt_osw *osw = nullptr;
    gtt_error err{};
    int rc = cmd_osw_open(argv[i], no_idx(argv[i + 1]), &osw, &osw_stream,
                          &idx_stream, &err);
    if (rc != kExitOk) {
        return rc;
    }
    gtt_osw_rebuild_options opts;
    gtt_osw_rebuild_options_init(&opts);
    if (min_size != 0) {
        opts.replace_min_size = min_size;
    }
    opts.match_slot_audio = format_opts.match_slot_audio;
    opts.target_sample_rate = format_opts.target_sample_rate;
    opts.target_channels = format_opts.target_channels;
    opts.bitrate_kbps = format_opts.bitrate_kbps;
    gtt_osw_rebuild_estimate est;
    gtt_status st = gtt_osw_rebuild_estimate_bytes(osw, argv[i + 2], &opts,
                                                   &est, &err);
    gtt_osw_close(osw);
    gtt_stream_close(idx_stream);
    gtt_stream_close(osw_stream);
    if (st != GTT_OK) {
        return fail(argv[i], st, err);
    }
    std::printf("osw  %" PRIu64 " bytes%s\nidx  %" PRIu64 " bytes\n"
                "slots %" PRIu32 " (%" PRIu32 " replaced)\n"
                "total %" PRIu64 " bytes%s\n",
                est.osw_bytes, est.approximate ? " (estimated)" : "",
                est.idx_bytes, est.entries, est.replaced,
                est.osw_bytes + est.idx_bytes,
                est.fits_index ? "" : " (does not fit the 32-bit .idx)");
    if (est.target_sample_rate > 0) {
        std::printf("audio %d Hz %d ch%s (%" PRIu32 " track(s) converted)\n",
                    est.target_sample_rate, est.target_channels,
                    est.profile_found ? "" : " fallback", est.converted);
    }
    return kExitOk;
}

int cmd_osw_unpack(int argc, char **argv) {
    bool force = false;
    int i = 0;
    for (; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--force" || arg == "-f") {
            force = true;
        } else if (!arg.empty() && arg[0] == '-') {
            std::fprintf(stderr, "error: unknown option %s\n", arg.c_str());
            return kExitUsage;
        } else {
            break;
        }
    }
    if (argc - i != 3) {
        std::fprintf(
            stderr,
            "error: osw unpack needs <archive.osw> <archive.osw.idx> <out-dir>\n");
        return kExitUsage;
    }
    gtt_stream *osw_stream = nullptr;
    gtt_stream *idx_stream = nullptr;
    gtt_osw *osw = nullptr;
    gtt_error err{};
    int rc = cmd_osw_open(argv[i], argv[i + 1], &osw, &osw_stream, &idx_stream,
                          &err);
    if (rc != kExitOk) {
        return rc;
    }
    gtt_osw_unpack_options opts;
    gtt_osw_unpack_options_init(&opts);
    opts.overwrite = force ? 1 : 0;
    opts.log = log_to_stderr;
    gtt_status st = gtt_osw_unpack(osw, argv[i + 2], &opts, &err);
    gtt_osw_close(osw);
    gtt_stream_close(idx_stream);
    gtt_stream_close(osw_stream);
    if (st != GTT_OK) {
        return fail(argv[i + 2], st, err);
    }
    std::printf("unpacked %s -> %s\n", argv[i], argv[i + 2]);
    return kExitOk;
}

int cmd_crc32(const char *path) {
    gtt_stream *stream = nullptr;
    gtt_error err{};
    gtt_status st = gtt_file_stream_open(path, GTT_OPEN_READ, &stream, &err);
    if (st != GTT_OK) {
        return fail(path, st, err);
    }
    unsigned char buffer[GTT_DEFAULT_BUFFER_SIZE];
    uint32_t crc = GTT_CRC32_INIT;
    uint64_t total = 0;
    for (;;) {
        size_t got = 0;
        st = gtt_stream_read(stream, buffer, sizeof(buffer), &got);
        if (st != GTT_OK) {
            gtt_stream_close(stream);
            return fail(path, st, err);
        }
        if (got == 0) {
            break;
        }
        crc = gtt_crc32(crc, buffer, got);
        total += got;
    }
    gtt_stream_close(stream);
    std::printf("%08" PRIX32 "  %" PRIu64 "  %s\n", crc, total, path);
    return kExitOk;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage();
        return kExitUsage;
    }
    std::string command = argv[1];
    if (command == "-h" || command == "--help" || command == "help") {
        print_usage();
        return kExitOk;
    }
    if (command == "--version") {
        std::printf("gtt-cli %s\n", gtt_version_string());
        return kExitOk;
    }
    if (command == "crc32") {
        if (argc != 3) {
            std::fprintf(stderr, "error: crc32 needs exactly one file\n");
            return kExitUsage;
        }
        return cmd_crc32(argv[2]);
    }
    if (command == "zip") {
        if (argc < 3) {
            print_usage();
            return kExitUsage;
        }
        std::string sub = argv[2];
        if (sub == "list" && argc == 4) {
            return cmd_zip_list(argv[3]);
        }
        if (sub == "extract" && argc == 6) {
            return cmd_zip_extract(argv[3], argv[4], argv[5]);
        }
        if (sub == "replace" && argc == 6) {
            return cmd_zip_replace(argv[3], argv[4], argv[5]);
        }
        if (sub == "compact" && argc == 5) {
            return cmd_zip_compact(argv[3], argv[4]);
        }
        print_usage();
        return kExitUsage;
    }
    if (command == "osw") {
        if (argc < 3) {
            print_usage();
            return kExitUsage;
        }
        std::string sub = argv[2];
        if (sub == "info" && argc == 5) {
            return cmd_osw_info(argv[3], no_idx(argv[4]));
        }
        if (sub == "list" && argc == 5) {
            return cmd_osw_list(argv[3], no_idx(argv[4]));
        }
        /* `osw list <file.osw>` for a vanilla archive without an .idx. */
        if (sub == "list" && argc == 4) {
            return cmd_osw_list(argv[3], nullptr);
        }
        if (sub == "pack") {
            return cmd_osw_pack(argc - 3, argv + 3);
        }
        if (sub == "apply") {
            return cmd_osw_apply(argc - 3, argv + 3);
        }
        if (sub == "estimate") {
            return cmd_osw_estimate(argc - 3, argv + 3);
        }
        if (sub == "profile") {
            return cmd_osw_profile(argc - 3, argv + 3);
        }
        if (sub == "convert") {
            return cmd_osw_convert(argc - 3, argv + 3);
        }
        if (sub == "unpack") {
            return cmd_osw_unpack(argc - 3, argv + 3);
        }
        print_usage();
        return kExitUsage;
    }
    print_usage();
    return kExitUsage;
}
